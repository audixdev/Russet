// SPDX-License-Identifier: GPL-3.0-or-later
//
// Runs a static arm64 Linux program on x86-64 under dynarmic. It exists to test the translator with ordinary Linux
// programs; it is no part of iCore, which answers macOS's system calls instead.
//
// Guest memory is host memory at the same addresses, as in ikernel. Each guest thread is a host thread with a Jit of
// its own. System calls that mean the same on both processors go to the host unchanged; those whose numbers, flags or
// structures differ are translated here, and any other answers ENOSYS (ARM64_RUN_TRACE=1 names them).
//
// Known gaps, which no test here needs: execve, and a signal that arrives between the check for one and a blocking
// system call waits until that call returns.

#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/A64/config.h>
#include <dynarmic/interface/exclusive_monitor.h>

#include <elf.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i64 = int64_t;
using Dynarmic::HaltReason;
using Dynarmic::A64::Vector;

namespace {

constexpr u64 kPage = 4096;
constexpr u64 kAddressMask = 0x00ffffffffffffffull;  // the top byte of a data address is ignored
constexpr HaltReason kHaltSvc = HaltReason::UserDefined1;
constexpr HaltReason kHaltSignal = HaltReason::UserDefined2;
constexpr HaltReason kHaltFault = HaltReason::UserDefined3;

[[noreturn]] void die(const std::string& what) {
  std::fprintf(stderr, "arm64-run: %s\n", what.c_str());
  _exit(125);
}

bool g_trace = false;
u64 g_brk_start = 0, g_brk = 0, g_brk_end = 0;
u64 g_sigreturn = 0;                      // a page with the code a signal handler returns to
std::atomic<u64> g_code_generation{0};    // rises when code may have changed: every Jit drops its translations

Dynarmic::ExclusiveMonitor& monitor() {
  static Dynarmic::ExclusiveMonitor m(256);
  return m;
}

// ---- Signals ------------------------------------------------------------------------------------------------------

// arm64's struct sigaction, as rt_sigaction takes it
struct GuestAction {
  u64 handler;
  u64 flags;
  u64 restorer;
  u64 mask;
};
GuestAction g_actions[65];
pthread_mutex_t g_actions_lock = PTHREAD_MUTEX_INITIALIZER;

// The kernel's arm64 signal frame (arch/arm64/include/uapi/asm/{sigcontext,ucontext}.h)
struct FpsimdContext {
  u32 magic, size, fpsr, fpcr;
  Vector v[32];
};
struct alignas(16) GuestMcontext {
  u64 fault_address, regs[31], sp, pc, pstate;
  alignas(16) u8 reserved[4096];
};
struct GuestUcontext {
  u64 flags, link;
  u64 stack_sp;
  int stack_flags, pad;
  u64 stack_size;
  u64 mask;
  u8 unused[120];
  GuestMcontext mcontext;
};
struct alignas(16) GuestFrame {
  siginfo_t info;
  GuestUcontext uc;
};
static_assert(sizeof(siginfo_t) == 128);
static_assert(offsetof(GuestUcontext, mcontext) == 176);
static_assert(offsetof(GuestMcontext, reserved) == 288);

constexpr u64 kSynchronous = 1ull << (SIGSEGV - 1) | 1ull << (SIGBUS - 1) | 1ull << (SIGILL - 1) |
                             1ull << (SIGFPE - 1) | 1ull << (SIGTRAP - 1);

struct Thread;
thread_local Thread* t_thread = nullptr;

struct Thread final : Dynarmic::A64::UserCallbacks {
  Dynarmic::A64::UserConfig config;
  std::unique_ptr<Dynarmic::A64::Jit> jit;
  u64 tpidr = 0;
  const u64 tpidrro = 0;
  u64 clear_tid = 0;
  u64 code_generation = 0;
  bool exiting = false;
  int exit_code = 0;

  // A fault or trap of the guest's, for the loop to deliver
  int fault_signal = 0, fault_code = 0;
  u64 fault_address = 0;

  // Signals the host handler took, for the loop to deliver
  volatile sig_atomic_t running = 0;
  std::atomic<u64> pending{0};
  siginfo_t pending_info[65]{};

  explicit Thread(size_t id) {
    config.callbacks = this;
    config.processor_id = id % 256;
    config.global_monitor = &monitor();
    config.fastmem_pointer = 0;
    config.fastmem_address_space_bits = 47;
    config.silently_mirror_fastmem = false;
    config.fastmem_exclusive_access = true;
    // Exclusive pairs as compare-and-swap, as ikernel has them
    config.unsafe_optimizations = true;
    config.optimizations |= Dynarmic::OptimizationFlag::Unsafe_IgnoreGlobalMonitor;
    // A fault stops the guest at the instruction, not at the end of its block
    config.check_halt_on_memory_access = true;
    config.enable_cycle_counting = false;
    config.wall_clock_cntpct = true;
    config.cntfrq_el0 = 1'000'000'000;
    config.tpidr_el0 = &tpidr;
    config.tpidrro_el0 = &tpidrro;
    config.code_cache_size = 32 * 1024 * 1024;
    jit = std::make_unique<Dynarmic::A64::Jit>(config);
  }

  void fault(int signal, int code, u64 address) {
    if (fault_signal) return;
    fault_signal = signal;
    fault_code = code;
    fault_address = address;
    jit->HaltExecution(kHaltFault);
  }

  // The translator calls these only for what its direct access could not do: an address that is not mapped, or one
  // with a tag in its top byte. The kernel does the copy, so a bad address is an error here and not a crash.
  template <typename T>
  T read(u64 address) {
    T value{};
    iovec local{&value, sizeof value}, remote{reinterpret_cast<void*>(address & kAddressMask), sizeof value};
    if (process_vm_readv(getpid(), &local, 1, &remote, 1, 0) != static_cast<ssize_t>(sizeof value))
      fault(SIGSEGV, SEGV_MAPERR, address);
    return value;
  }
  template <typename T>
  void write(u64 address, T value) {
    iovec local{&value, sizeof value}, remote{reinterpret_cast<void*>(address & kAddressMask), sizeof value};
    if (process_vm_writev(getpid(), &local, 1, &remote, 1, 0) != static_cast<ssize_t>(sizeof value))
      fault(SIGSEGV, SEGV_ACCERR, address);
  }
  template <typename T>
  bool exchange(u64 address, T value, T expected) {
    const u64 a = address & kAddressMask;
    (void)read<T>(address);
    if (fault_signal) return false;
    return __atomic_compare_exchange_n(reinterpret_cast<T*>(a), &expected, value, false, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST);
  }

  std::optional<u32> MemoryReadCode(u64 a) override {
    u32 word;
    iovec local{&word, 4}, remote{reinterpret_cast<void*>(a), 4};
    if (process_vm_readv(getpid(), &local, 1, &remote, 1, 0) != 4) return std::nullopt;
    return word;
  }
  u8 MemoryRead8(u64 a) override { return read<u8>(a); }
  uint16_t MemoryRead16(u64 a) override { return read<uint16_t>(a); }
  u32 MemoryRead32(u64 a) override { return read<u32>(a); }
  u64 MemoryRead64(u64 a) override { return read<u64>(a); }
  Vector MemoryRead128(u64 a) override { return read<Vector>(a); }
  void MemoryWrite8(u64 a, u8 v) override { write(a, v); }
  void MemoryWrite16(u64 a, uint16_t v) override { write(a, v); }
  void MemoryWrite32(u64 a, u32 v) override { write(a, v); }
  void MemoryWrite64(u64 a, u64 v) override { write(a, v); }
  void MemoryWrite128(u64 a, Vector v) override { write(a, v); }
  bool MemoryWriteExclusive8(u64 a, u8 v, u8 e) override { return exchange(a, v, e); }
  bool MemoryWriteExclusive16(u64 a, uint16_t v, uint16_t e) override { return exchange(a, v, e); }
  bool MemoryWriteExclusive32(u64 a, u32 v, u32 e) override { return exchange(a, v, e); }
  bool MemoryWriteExclusive64(u64 a, u64 v, u64 e) override { return exchange(a, v, e); }
  bool MemoryWriteExclusive128(u64 a, Vector v, Vector e) override {
    using u128 = unsigned __int128;
    return exchange(a, u128{v[1]} << 64 | v[0], u128{e[1]} << 64 | e[0]);
  }

  void InterpreterFallback(u64 pc, size_t) override {
    jit->SetPC(pc);
    fault(SIGILL, ILL_ILLOPC, pc);
  }
  void CallSVC(u32) override { jit->HaltExecution(kHaltSvc); }
  void ExceptionRaised(u64 pc, Dynarmic::A64::Exception e) override {
    using E = Dynarmic::A64::Exception;
    switch (e) {
      case E::WaitForInterrupt:
      case E::WaitForEvent:
      case E::SendEvent:
      case E::SendEventLocal:
      case E::Yield:
        jit->SetPC(pc + 4);
        return;
      case E::Breakpoint:
        jit->SetPC(pc);
        fault(SIGTRAP, TRAP_BRKPT, pc);
        return;
      case E::NoExecuteFault:
        jit->SetPC(pc);
        fault(SIGSEGV, SEGV_MAPERR, pc);
        return;
      default:
        jit->SetPC(pc);
        fault(SIGILL, ILL_ILLOPC, pc);
    }
  }
  void InstructionCacheOperationRaised(Dynarmic::A64::InstructionCacheOperation, u64) override {
    g_code_generation.fetch_add(1);
    jit->HaltExecution(HaltReason::CacheInvalidation);
  }
  void AddTicks(u64) override {}
  u64 GetTicksRemaining() override { return ~0ull; }
  u64 GetCNTPCT() override {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return u64(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
  }

  void run();
  void deliver(int signal, const siginfo_t& info);
  void take_signals(bool interrupted_call, bool restartable, u64 call_x0);
  void sigreturn();
  void syscall();
  i64 clone_thread(u64 flags, u64 stack, u64 parent_tid, u64 tls, u64 child_tid);
};

i64 host(long number, u64 a = 0, u64 b = 0, u64 c = 0, u64 d = 0, u64 e = 0, u64 f = 0) {
  const long r = ::syscall(number, a, b, c, d, e, f);
  return r == -1 ? -errno : r;
}

// Async-signal-safe: notes the signal and stops translated code at the next block.
void host_handler(int signal, siginfo_t* info, void*) {
  const int saved = errno;
  if (Thread* t = t_thread) {
    t->pending_info[signal] = *info;
    t->pending.fetch_or(1ull << (signal - 1));
    if (t->running) t->jit->HaltExecution(kHaltSignal);
  }
  errno = saved;
}

// Ends the process as the signal would have, so that a parent sees the same status.
[[noreturn]] void die_of(int signal) {
  struct sigaction dfl {};
  dfl.sa_handler = SIG_DFL;
  sigaction(signal, &dfl, nullptr);
  u64 none = 0;
  host(SYS_rt_sigprocmask, SIG_SETMASK, reinterpret_cast<u64>(&none), 0, 8);
  raise(signal);
  _exit(128 + signal);
}

void Thread::deliver(int signal, const siginfo_t& info) {
  pthread_mutex_lock(&g_actions_lock);
  const GuestAction action = g_actions[signal];
  if (action.flags & SA_RESETHAND) g_actions[signal].handler = 0;
  pthread_mutex_unlock(&g_actions_lock);
  if (action.handler <= 1) {
    if (action.handler == 1 && !(kSynchronous >> (signal - 1) & 1)) return;
    if (kSynchronous >> (signal - 1) & 1)
      std::fprintf(stderr, "arm64-run: guest signal %d at pc 0x%llx, address 0x%llx\n", signal,
                   static_cast<unsigned long long>(jit->GetPC()), static_cast<unsigned long long>(fault_address));
    die_of(signal);
  }

  const u64 sp = (jit->GetSP() - sizeof(GuestFrame)) & ~15ull;
  auto* frame = reinterpret_cast<GuestFrame*>(sp);
  std::memset(static_cast<void*>(frame), 0, sizeof *frame);
  frame->info = info;
  auto& m = frame->uc.mcontext;
  const auto regs = jit->GetRegisters();
  std::memcpy(m.regs, regs.data(), sizeof m.regs);
  m.fault_address = info.si_signo == SIGSEGV ? reinterpret_cast<u64>(info.si_addr) : 0;
  m.sp = jit->GetSP();
  m.pc = jit->GetPC();
  m.pstate = jit->GetPstate();
  auto* fp = reinterpret_cast<FpsimdContext*>(m.reserved);
  fp->magic = 0x46508001;
  fp->size = sizeof *fp;
  fp->fpsr = jit->GetFpsr();
  fp->fpcr = jit->GetFpcr();
  const auto vectors = jit->GetVectors();
  std::memcpy(fp->v, vectors.data(), sizeof fp->v);

  u64 block = action.mask & ~kSynchronous;
  if (!(action.flags & SA_NODEFER)) block |= (1ull << (signal - 1)) & ~kSynchronous;
  host(SYS_rt_sigprocmask, SIG_BLOCK, reinterpret_cast<u64>(&block), reinterpret_cast<u64>(&frame->uc.mask), 8);

  jit->SetSP(sp);
  jit->SetPC(action.handler);
  jit->SetRegister(0, signal);
  jit->SetRegister(1, reinterpret_cast<u64>(&frame->info));
  jit->SetRegister(2, reinterpret_cast<u64>(&frame->uc));
  jit->SetRegister(30, g_sigreturn);
}

void Thread::sigreturn() {
  const auto* frame = reinterpret_cast<const GuestFrame*>(jit->GetSP());
  const auto& m = frame->uc.mcontext;
  std::array<u64, 31> regs;
  std::memcpy(regs.data(), m.regs, sizeof m.regs);
  jit->SetRegisters(regs);
  const auto* fp = reinterpret_cast<const FpsimdContext*>(m.reserved);
  std::array<Vector, 32> vectors;
  std::memcpy(vectors.data(), fp->v, sizeof fp->v);
  jit->SetVectors(vectors);
  jit->SetFpcr(fp->fpcr);
  jit->SetFpsr(fp->fpsr);
  jit->SetPstate(static_cast<u32>(m.pstate));
  jit->SetSP(m.sp);
  jit->SetPC(m.pc);
  u64 mask = frame->uc.mask & ~kSynchronous;
  host(SYS_rt_sigprocmask, SIG_SETMASK, reinterpret_cast<u64>(&mask), 0, 8);
}

// Whether SA_RESTART covers a call. Linux never restarts one that waits for a time or a signal (signal(7)).
bool is_restartable(u64 number, u64 futex_timeout) {
  switch (number) {
    case 73:   // ppoll
    case 101:  // nanosleep
    case 115:  // clock_nanosleep
    case 133:  // rt_sigsuspend
    case 139:  // rt_sigreturn
      return false;
    case 98: return futex_timeout == 0;
    default: return true;
  }
}

// Delivers what the host handler noted. interrupted_call: a system call has just answered EINTR for it.
void Thread::take_signals(bool interrupted_call, bool restartable, u64 call_x0) {
  u64 set = pending.exchange(0);
  while (set) {
    const int signal = __builtin_ctzll(set) + 1;
    set &= set - 1;
    pthread_mutex_lock(&g_actions_lock);
    const bool restart = restartable && (g_actions[signal].handler <= 1 || (g_actions[signal].flags & SA_RESTART));
    pthread_mutex_unlock(&g_actions_lock);
    if (interrupted_call && restart) {  // back to the svc, with the argument its result replaced
      jit->SetRegister(0, call_x0);
      jit->SetPC(jit->GetPC() - 4);
    }
    interrupted_call = false;
    deliver(signal, pending_info[signal]);
  }
}

void Thread::run() {
  t_thread = this;
  while (!exiting) {
    if (const u64 g = g_code_generation.load(); g != code_generation) {
      code_generation = g;
      jit->ClearCache();
    }
    running = 1;
    if (pending.load()) jit->HaltExecution(kHaltSignal);  // one that came before `running`
    const HaltReason why = jit->Run();
    running = 0;
    jit->ClearHalt(kHaltSvc | kHaltSignal | kHaltFault);
    if (fault_signal) {
      siginfo_t info{};
      info.si_signo = fault_signal;
      info.si_code = fault_code;
      info.si_addr = reinterpret_cast<void*>(fault_address);
      const int signal = fault_signal;
      deliver(signal, info);
      fault_signal = 0;
      continue;
    }
    if (Dynarmic::Has(why, kHaltSvc)) {
      const u64 x0 = jit->GetRegister(0);
      const u64 number = jit->GetRegister(8), x3 = jit->GetRegister(3);
      syscall();
      if (pending.load()) take_signals(static_cast<i64>(jit->GetRegister(0)) == -EINTR, is_restartable(number, x3), x0);
    } else if (pending.load()) {
      take_signals(false, false, 0);
    }
  }
}

// ---- System calls -------------------------------------------------------------------------------------------------

// The four open flags whose values the two processors swap
u64 open_flags_to_host(u64 f) {
  u64 h = f & ~0740000ull;
  if (f & 0040000) h |= O_DIRECTORY;
  if (f & 0100000) h |= O_NOFOLLOW;
  if (f & 0200000) h |= O_DIRECT;
  return h;  // O_LARGEFILE means nothing on a 64-bit host
}
u64 open_flags_to_guest(u64 f) {
  u64 g = f & ~0740000ull;
  if (f & 0200000) g |= 0040000;
  if (f & 0400000) g |= 0100000;
  if (f & 0040000) g |= 0200000;
  return g;
}

struct GuestStat {
  u64 dev, ino;
  u32 mode, nlink, uid, gid;
  u64 rdev, pad1;
  i64 size;
  int blksize, pad2;
  i64 blocks;
  i64 atime, atime_ns, mtime, mtime_ns, ctime, ctime_ns;
  u32 unused[2];
};
static_assert(sizeof(GuestStat) == 128);

i64 give_stat(i64 result, const struct stat& s, u64 out) {
  if (result < 0) return result;
  GuestStat g{};
  g.dev = s.st_dev;
  g.ino = s.st_ino;
  g.mode = s.st_mode;
  g.nlink = s.st_nlink;
  g.uid = s.st_uid;
  g.gid = s.st_gid;
  g.rdev = s.st_rdev;
  g.size = s.st_size;
  g.blksize = s.st_blksize;
  g.blocks = s.st_blocks;
  g.atime = s.st_atim.tv_sec;
  g.atime_ns = s.st_atim.tv_nsec;
  g.mtime = s.st_mtim.tv_sec;
  g.mtime_ns = s.st_mtim.tv_nsec;
  g.ctime = s.st_ctim.tv_sec;
  g.ctime_ns = s.st_ctim.tv_nsec;
  std::memcpy(reinterpret_cast<void*>(out), &g, sizeof g);
  return 0;
}

// arm64 number -> x86-64 number, for the calls whose arguments are the same on both
int same_call(u64 n) {
  switch (n) {
    case 17: return SYS_getcwd;
    case 19: return SYS_eventfd2;
    case 23: return SYS_dup;
    case 24: return SYS_dup3;
    case 29: return SYS_ioctl;
    case 32: return SYS_flock;
    case 34: return SYS_mkdirat;
    case 35: return SYS_unlinkat;
    case 36: return SYS_symlinkat;
    case 37: return SYS_linkat;
    case 38: return SYS_renameat;
    case 45: return SYS_truncate;
    case 46: return SYS_ftruncate;
    case 48: return SYS_faccessat;
    case 49: return SYS_chdir;
    case 52: return SYS_fchmod;
    case 53: return SYS_fchmodat;
    case 57: return SYS_close;
    case 61: return SYS_getdents64;
    case 62: return SYS_lseek;
    case 63: return SYS_read;
    case 64: return SYS_write;
    case 65: return SYS_readv;
    case 66: return SYS_writev;
    case 67: return SYS_pread64;
    case 68: return SYS_pwrite64;
    case 73: return SYS_ppoll;
    case 78: return SYS_readlinkat;
    case 82: return SYS_fsync;
    case 83: return SYS_fdatasync;
    case 88: return SYS_utimensat;
    case 98: return SYS_futex;
    case 101: return SYS_nanosleep;
    case 103: return SYS_setitimer;
    case 113: return SYS_clock_gettime;
    case 114: return SYS_clock_getres;
    case 115: return SYS_clock_nanosleep;
    case 118: return SYS_sched_setparam;
    case 122: return SYS_sched_setaffinity;
    case 123: return SYS_sched_getaffinity;
    case 124: return SYS_sched_yield;
    case 129: return SYS_kill;
    case 130: return SYS_tkill;
    case 131: return SYS_tgkill;
    case 153: return SYS_times;
    case 165: return SYS_getrusage;
    case 166: return SYS_umask;
    case 169: return SYS_gettimeofday;
    case 172: return SYS_getpid;
    case 173: return SYS_getppid;
    case 174: return SYS_getuid;
    case 175: return SYS_geteuid;
    case 176: return SYS_getgid;
    case 177: return SYS_getegid;
    case 178: return SYS_gettid;
    case 179: return SYS_sysinfo;
    case 233: return SYS_madvise;
    case 260: return SYS_wait4;
    case 261: return SYS_prlimit64;
    case 276: return SYS_renameat2;
    case 278: return SYS_getrandom;
    case 283: return SYS_membarrier;
    case 291: return SYS_statx;
    default: return -1;
  }
}

std::atomic<size_t> g_next_thread{1};

struct Start {
  std::unique_ptr<Thread> thread;
  u64 flags, parent_tid, child_tid;
  std::atomic<int> tid{0};
};

void* thread_main(void* p) {
  auto* start = static_cast<Start*>(p);
  std::unique_ptr<Thread> t = std::move(start->thread);
  const int tid = gettid();
  if (start->flags & CLONE_PARENT_SETTID) *reinterpret_cast<int*>(start->parent_tid) = tid;
  if (start->flags & CLONE_CHILD_SETTID) *reinterpret_cast<int*>(start->child_tid) = tid;
  if (start->flags & CLONE_CHILD_CLEARTID) t->clear_tid = start->child_tid;
  t_thread = t.get();
  start->tid.store(tid);
  start->tid.notify_one();  // `start` is gone from here on
  t->run();
  u64 all = ~0ull;  // no guest signal finds this thread once its Jit is gone
  host(SYS_rt_sigprocmask, SIG_SETMASK, reinterpret_cast<u64>(&all), 0, 8);
  t_thread = nullptr;
  const u64 clear = t->clear_tid;
  t.reset();
  if (clear) {
    __atomic_store_n(reinterpret_cast<int*>(clear), 0, __ATOMIC_SEQ_CST);
    host(SYS_futex, clear, FUTEX_WAKE, 1);
  }
  return nullptr;
}

i64 Thread::clone_thread(u64 flags, u64 stack, u64 parent_tid, u64 tls, u64 child_tid) {
  if (!(flags & CLONE_VM) || (flags & CLONE_VFORK)) {
    // A new process. vfork's sharing of memory is an optimisation a program cannot rely on seeing.
    const pid_t pid = fork();
    if (pid != 0) return pid < 0 ? -errno : pid;
    if (stack) jit->SetSP(stack);
    if (flags & CLONE_SETTLS) tpidr = tls;
    if (flags & CLONE_CHILD_SETTID) *reinterpret_cast<int*>(child_tid) = gettid();
    pending.store(0);
    return 0;
  }
  auto* start = new Start;
  start->thread = std::make_unique<Thread>(g_next_thread++);
  Thread& t = *start->thread;
  start->flags = flags;
  start->parent_tid = parent_tid;
  start->child_tid = child_tid;
  t.jit->SetRegisters(jit->GetRegisters());
  t.jit->SetVectors(jit->GetVectors());
  t.jit->SetFpcr(jit->GetFpcr());
  t.jit->SetPstate(jit->GetPstate());
  t.jit->SetPC(jit->GetPC());
  t.jit->SetSP(stack);
  t.jit->SetRegister(0, 0);
  t.tpidr = flags & CLONE_SETTLS ? tls : tpidr;
  t.code_generation = code_generation;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  pthread_t thread;
  const int error = pthread_create(&thread, &attr, thread_main, start);
  pthread_attr_destroy(&attr);
  if (error) {
    delete start;
    return -error;
  }
  start->tid.wait(0);
  const int tid = start->tid.load();
  delete start;
  return tid;
}

void Thread::syscall() {
  const u64 n = jit->GetRegister(8);
  u64 a[6];
  for (int i = 0; i < 6; ++i) a[i] = jit->GetRegister(i);
  i64 r = -ENOSYS;
  // Guest code is never the host's to execute.
  const auto protection = [](u64 p) { return p & (PROT_READ | PROT_WRITE | PROT_EXEC) & PROT_EXEC ? (p & ~u64(PROT_EXEC)) | PROT_READ : p; };
  switch (n) {
    case 25:  // fcntl
      if (a[1] == F_SETFL) a[2] = open_flags_to_host(a[2]);
      r = host(SYS_fcntl, a[0], a[1], a[2]);
      if (a[1] == F_GETFL && r >= 0) r = open_flags_to_guest(r);
      break;
    case 56: r = host(SYS_openat, a[0], a[1], open_flags_to_host(a[2]), a[3]); break;
    case 59: r = host(SYS_pipe2, a[0], open_flags_to_host(a[1])); break;
    case 79: {  // newfstatat
      struct stat s;
      r = give_stat(host(SYS_newfstatat, a[0], a[1], reinterpret_cast<u64>(&s), a[3]), s, a[2]);
      break;
    }
    case 80: {  // fstat
      struct stat s;
      r = give_stat(host(SYS_fstat, a[0], reinterpret_cast<u64>(&s)), s, a[1]);
      break;
    }
    case 93:  // exit
      exiting = true;
      exit_code = static_cast<int>(a[0]);
      return;
    case 94: _exit(static_cast<int>(a[0]));  // exit_group
    case 96:                                 // set_tid_address
      clear_tid = a[0];
      r = gettid();
      break;
    case 99: r = 0; break;  // set_robust_list: the host thread has its own
    case 134: {             // rt_sigaction
      const int signal = static_cast<int>(a[0]);
      if (signal < 1 || signal > 64 || (a[1] && (signal == SIGKILL || signal == SIGSTOP))) {
        r = -EINVAL;
        break;
      }
      pthread_mutex_lock(&g_actions_lock);
      const GuestAction old = g_actions[signal];
      if (a[1]) {
        std::memcpy(&g_actions[signal], reinterpret_cast<void*>(a[1]), sizeof(GuestAction));
        if (!(kSynchronous >> (signal - 1) & 1)) {
          struct sigaction h {};
          const u64 handler = g_actions[signal].handler;
          if (handler <= 1) {
            h.sa_handler = handler ? SIG_IGN : SIG_DFL;
          } else {
            h.sa_sigaction = host_handler;
            h.sa_flags = SA_SIGINFO | SA_ONSTACK;
            sigfillset(&h.sa_mask);
          }
          sigaction(signal, &h, nullptr);
        }
      }
      pthread_mutex_unlock(&g_actions_lock);
      if (a[2]) std::memcpy(reinterpret_cast<void*>(a[2]), &old, sizeof old);
      r = 0;
      break;
    }
    case 133: {  // rt_sigsuspend
      u64 mask = *reinterpret_cast<u64*>(a[0]) & ~kSynchronous;
      r = host(SYS_rt_sigsuspend, reinterpret_cast<u64>(&mask), 8);
      break;
    }
    case 135: {  // rt_sigprocmask, but never of the signals the translator itself needs
      u64 mask = 0;
      if (a[1]) mask = *reinterpret_cast<u64*>(a[1]) & ~kSynchronous;
      r = host(SYS_rt_sigprocmask, a[0], a[1] ? reinterpret_cast<u64>(&mask) : 0, a[2], a[3]);
      break;
    }
    case 139: sigreturn(); return;
    case 160: {  // uname
      r = host(SYS_uname, a[0]);
      if (r == 0) std::strcpy(reinterpret_cast<utsname*>(a[0])->machine, "aarch64");
      break;
    }
    case 214:  // brk
      if (a[0] >= g_brk_start && a[0] <= g_brk_end) g_brk = a[0];
      r = g_brk;
      break;
    case 215:  // munmap
      r = host(SYS_munmap, a[0], a[1]);
      g_code_generation.fetch_add(1);
      break;
    case 216: r = host(SYS_mremap, a[0], a[1], a[2], a[3], a[4]); break;
    case 220: r = clone_thread(a[0], a[1], a[2], a[3], a[4]); break;
    case 222:  // mmap
      r = host(SYS_mmap, a[0], a[1], protection(a[2]), a[3], a[4], a[5]);
      if (a[3] & MAP_FIXED) g_code_generation.fetch_add(1);
      break;
    case 226:  // mprotect
      r = host(SYS_mprotect, a[0], a[1], protection(a[2]));
      if (a[2] & PROT_EXEC) g_code_generation.fetch_add(1);
      break;
    default:
      if (const int number = same_call(n); number >= 0)
        r = host(number, a[0], a[1], a[2], a[3], a[4], a[5]);
      else if (g_trace)
        std::fprintf(stderr, "arm64-run: no system call %llu\n", static_cast<unsigned long long>(n));
  }
  jit->SetRegister(0, static_cast<u64>(r));
}

// ---- Loading ------------------------------------------------------------------------------------------------------

struct Program {
  u64 entry = 0, headers = 0, header_count = 0;
};

Program load(const char* path) {
  const int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) die(std::string(path) + ": " + std::strerror(errno));
  Elf64_Ehdr e;
  if (pread(fd, &e, sizeof e, 0) != sizeof e || std::memcmp(e.e_ident, ELFMAG, SELFMAG) != 0)
    die(std::string(path) + ": not an ELF program");
  if (e.e_machine != EM_AARCH64 || e.e_ident[EI_CLASS] != ELFCLASS64 || (e.e_type != ET_EXEC && e.e_type != ET_DYN))
    die(std::string(path) + ": not a 64-bit arm64 program");
  std::vector<Elf64_Phdr> ph(e.e_phnum);
  const ssize_t size = static_cast<ssize_t>(ph.size() * sizeof(Elf64_Phdr));
  if (e.e_phentsize != sizeof(Elf64_Phdr) || pread(fd, ph.data(), size, e.e_phoff) != size)
    die(std::string(path) + ": bad program headers");

  u64 lo = ~0ull, hi = 0;
  for (const auto& p : ph) {
    if (p.p_type == PT_INTERP) die(std::string(path) + ": dynamically linked; only static programs run");
    if (p.p_type != PT_LOAD) continue;
    lo = std::min(lo, p.p_vaddr & ~(kPage - 1));
    hi = std::max(hi, (p.p_vaddr + p.p_memsz + kPage - 1) & ~(kPage - 1));
  }
  if (lo >= hi) die(std::string(path) + ": nothing to load");

  constexpr u64 kBrk = 64ull * 1024 * 1024;
  void* const want = e.e_type == ET_EXEC ? reinterpret_cast<void*>(lo) : nullptr;
  void* const got = mmap(want, hi - lo + kBrk, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | (want ? MAP_FIXED_NOREPLACE : 0), -1, 0);
  if (got == MAP_FAILED || (want && got != want)) die(std::string(path) + ": its addresses are taken");
  const u64 bias = reinterpret_cast<u64>(got) - lo;

  Program program{e.e_entry + bias, 0, e.e_phnum};
  for (const auto& p : ph) {
    if (p.p_type != PT_LOAD) continue;
    const u64 start = p.p_vaddr + bias, first = start & ~(kPage - 1);
    const u64 length = ((start + p.p_memsz + kPage - 1) & ~(kPage - 1)) - first;
    if (mprotect(reinterpret_cast<void*>(first), length, PROT_READ | PROT_WRITE) != 0) die("mprotect");
    for (u64 done = 0; done < p.p_filesz;) {
      const ssize_t n = pread(fd, reinterpret_cast<void*>(start + done), p.p_filesz - done, p.p_offset + done);
      if (n <= 0) die(std::string(path) + ": cut short");
      done += n;
    }
    if (!(p.p_flags & PF_W)) mprotect(reinterpret_cast<void*>(first), length, PROT_READ);
    if (e.e_phoff >= p.p_offset && e.e_phoff < p.p_offset + p.p_filesz) program.headers = start + e.e_phoff - p.p_offset;
  }
  close(fd);
  g_brk_start = g_brk = hi + bias;
  g_brk_end = g_brk_start + kBrk;
  mprotect(reinterpret_cast<void*>(g_brk_start), kBrk, PROT_READ | PROT_WRITE);
  return program;
}

// The stack as the kernel leaves it for a new program; returns the stack pointer.
u64 make_stack(const Program& program, int argc, char** argv, char** envp) {
  constexpr size_t kSize = 8 * 1024 * 1024;
  auto* const base = static_cast<char*>(
      mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (base == MAP_FAILED) die("no memory for the stack");
  char* top = base + kSize;
  const auto push = [&](const void* data, size_t n) {
    top -= n;
    std::memcpy(top, data, n);
    return reinterpret_cast<u64>(top);
  };
  std::vector<u64> words{static_cast<u64>(argc)};
  const u64 name = push(argv[0], std::strlen(argv[0]) + 1);
  for (int i = 0; i < argc; ++i) words.push_back(push(argv[i], std::strlen(argv[i]) + 1));
  words.push_back(0);
  for (char** e = envp; *e; ++e) words.push_back(push(*e, std::strlen(*e) + 1));
  words.push_back(0);
  u8 random[16];
  if (getentropy(random, sizeof random) != 0) die("getentropy");
  const u64 random_at = push(random, sizeof random);
  // FP, ASIMD, AES, PMULL, SHA1, SHA2, CRC32 and the LSE atomics
  constexpr u64 kHwcap = 1 << 0 | 1 << 1 | 1 << 3 | 1 << 4 | 1 << 5 | 1 << 6 | 1 << 7 | 1 << 8;
  for (const auto& [key, value] : std::initializer_list<std::pair<u64, u64>>{
           {AT_PHDR, program.headers}, {AT_PHENT, sizeof(Elf64_Phdr)}, {AT_PHNUM, program.header_count},
           {AT_PAGESZ, kPage}, {AT_ENTRY, program.entry}, {AT_UID, getuid()}, {AT_EUID, geteuid()},
           {AT_GID, getgid()}, {AT_EGID, getegid()}, {AT_SECURE, 0}, {AT_HWCAP, kHwcap}, {AT_CLKTCK, 100},
           {AT_RANDOM, random_at}, {AT_EXECFN, name}, {AT_NULL, 0}}) {
    words.push_back(key);
    words.push_back(value);
  }
  const u64 sp = (reinterpret_cast<u64>(top) - words.size() * 8) & ~15ull;
  std::memcpy(reinterpret_cast<void*>(sp), words.data(), words.size() * 8);
  return sp;
}

}  // namespace

int main(int argc, char** argv, char** envp) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: arm64-run PROGRAM [ARGUMENT]...\nruns a static arm64 Linux program\n");
    return 125;
  }
  g_trace = std::getenv("ARM64_RUN_TRACE") != nullptr;
  const Program program = load(argv[1]);
  const u32 trampoline[] = {0xd2801168, 0xd4000001};  // mov x8, #139 (rt_sigreturn); svc #0
  void* page = mmap(nullptr, kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (page == MAP_FAILED) die("no memory");
  std::memcpy(page, trampoline, sizeof trampoline);
  mprotect(page, kPage, PROT_READ);
  g_sigreturn = reinterpret_cast<u64>(page);

  // Never freed: a detached thread may still run when main's guest thread ends.
  auto* const thread = new Thread(0);
  thread->jit->SetSP(make_stack(program, argc - 1, argv + 1, envp));
  thread->jit->SetPC(program.entry);
  thread->run();
  // The first guest thread left by exit(), not exit_group(): the others go on.
  t_thread = nullptr;
  host(SYS_exit, thread->exit_code);
}
