// SPDX-License-Identifier: GPL-3.0-or-later
// Follows x86Sim's tools/launcher/core/src/retail/run.rs (GPL-3.0-or-later).
#include "session/boot.hpp"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "install/files.hpp"
#include "session/links.hpp"
#include "session/namespace.hpp"
#include "session/starting.hpp"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace russet {
namespace {

constexpr const char* kShellJob = "Library/LaunchDaemons/dev.russet.shell.plist";
constexpr const char* kShellSocket = "private/var/run/russet-shell";

constexpr const char* kShutdownJob = "Library/LaunchDaemons/dev.russet.shutdown.plist";
constexpr const char* kShutdownSocket = "private/var/run/russet-shutdown";

volatile sig_atomic_t stop_signals = 0;
void on_stop(int) { stop_signals = stop_signals + 1; }

[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what + ": " + std::strerror(errno)); }

std::string contents(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

int open_log(const fs::path& p) {
  const int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0) fail(p.string());
  return fd;
}

pid_t start_helper(const std::vector<std::string>& args, const std::vector<std::string>& environment, int log, int out = -1) {
  std::vector<char*> argv, env;
  for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  for (const auto& e : environment) env.push_back(const_cast<char*>(e.c_str()));
  for (char** e = environ; *e; ++e) env.push_back(*e);
  env.push_back(nullptr);
  const pid_t parent = getpid();
  const pid_t child = fork();
  if (child < 0) fail("fork");
  if (child > 0) return child;
  prctl(PR_SET_PDEATHSIG, SIGKILL);
  if (getppid() != parent) _exit(126);
  const int null = open("/dev/null", O_RDONLY);
  dup2(null, 0);
  dup2(out < 0 ? log : out, 1);
  dup2(log, 2);
  execve(argv[0], argv.data(), env.data());
  _exit(127);
}

int wait_for(pid_t child) {
  int status = 0;
  while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

void run_fwprep(const BootOptions& o, const char* command, const fs::path& root, int log) {
  if (const int r = wait_for(start_helper({o.fwprep, command, "-root", root}, {}, log)))
    throw std::runtime_error(std::string("preparing macOS failed (fwprep ") + command + ": " + std::to_string(r) + ")");
}

// Copies the files that differ, each as a new one: a running program keeps the old one.
void copy_changed(const fs::path& from, const fs::path& to) {
  fs::create_directories(to);
  for (const auto& e : fs::directory_iterator(from)) {
    const fs::path d = to / e.path().filename();
    if (e.is_directory()) {
      copy_changed(e.path(), d);
    } else if (!fs::exists(d) || contents(e.path()) != contents(d)) {
      fs::remove(d);
      fs::copy_file(e.path(), d);
      fs::permissions(d, fs::perms::owner_write, fs::perm_options::add);
    }
  }
}

// The graphics programs' own cache. Each build has one to itself: another's answers and pipelines need not fit it.
fs::path gpu_cache(const BootOptions& o) {
  const std::string build = fs::canonical(o.gpu_host).string() + "\n" + fs::canonical(o.guest_tools).string();
  char name[32];
  snprintf(name, sizeof name, "gpu-%016zx", std::hash<std::string>{}(build));
  return o.cache / name;
}

// Those of other builds, after an update of Russet. Only while no macOS runs.
void remove_old_gpu_caches(const BootOptions& o) {
  if (o.gpu_host.empty()) return;
  const fs::path own = gpu_cache(o);
  std::vector<fs::path> old;
  for (const auto& e : fs::directory_iterator(o.cache))
    if (const std::string name = e.path().filename(); (name == "gpu" || name.starts_with("gpu-")) && e.path() != own && e.is_directory())
      old.push_back(e.path());
  for (const auto& folder : old) remove_tree(folder);
}

// Once for all machines of a system, while none runs: every machine shares these files, and iCore maps them.
// Machines hold the lock shared as long as they run.
int share_system(const BootOptions& o, int log) {
  const int lock = open((o.system / ".in-use").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (lock < 0) fail((o.system / ".in-use").string());
  if (flock(lock, LOCK_EX | LOCK_NB) == 0) {
    run_fwprep(o, "cache", o.system / "root", log);
    remove_old_gpu_caches(o);
  }
  if (flock(lock, LOCK_SH) != 0) fail("locking the installed macOS");
  return lock;
}

// A LaunchDaemon that runs `command` for each connection to a socket of its own, the connection its input and output
void install_job(const fs::path& root, const char* job, const char* socket, const std::string& name, const std::string& command) {
  const fs::path file = root / job;
  fs::create_directories(file.parent_path());
  fs::remove(root / socket);
  write_file(file, R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>)" + name + R"(</string>
  <key>ProgramArguments</key>
  <array>
    <string>/bin/sh</string><string>-c</string>
    <string>)" + command + R"(</string>
  </array>
  <key>inetdCompatibility</key><dict><key>Wait</key><false/></dict>
  <key>Sockets</key>
  <dict>
    <key>Listeners</key>
    <dict>
      <key>SockPathName</key><string>/)" + socket + R"(</string>
      <key>SockPathMode</key><integer>384</integer>
    </dict>
  </dict>
</dict>
</plist>
)");
}

void install_jobs(const fs::path& root, bool shell) {
  install_job(root, kShutdownJob, kShutdownSocket, "dev.russet.shutdown", "exec /sbin/shutdown -h now");
  if (!shell) {
    fs::remove(root / kShellJob);
    return;
  }
  // Its first line says whether it gets a terminal.
  install_job(root, kShellJob, kShellSocket, "dev.russet.shell",
              "read -r mode; export HOME=/var/root TERM=xterm-256color PATH=/usr/bin:/bin:/usr/sbin:/sbin; cd; case $mode in "
              "terminal) exec /usr/bin/script -q /dev/null /bin/zsh -il;; *) exec /bin/zsh;; esac");
}

void prepare(const BootOptions& o, const fs::path& root, int log) {
  // fwprep made one identity (serial number and the like) for the installed system; iCore makes a machine its own.
  const fs::path own = o.machine / ".identity";
  if (!fs::exists(own)) {
    for (const char* f : {"device-identity", ".device-identity.lock"}) fs::remove(root / "private/var/db/idroid" / f);
    write_file(own, "own\n");
  }
  copy_changed(o.guest_tools / "usr", root / "usr");
  copy_changed(o.guest_tools / "Library", root / "Library");
  const fs::path metal = "System/Library/Extensions/reims-graphics.bundle";
  if (o.gpu_host.empty()) remove_tree(root / metal);
  else copy_changed(o.guest_tools / metal, root / metal);
  install_jobs(root, o.shell);
  run_fwprep(o, "registry", root, log);
  run_fwprep(o, "job", root, log);
}

// Whether a program accepts connections at the socket. Its file is there earlier: gpu-host makes it before it has a
// graphics device.
bool listening(const fs::path& socket) {
  std::ifstream sockets("/proc/net/unix");
  for (std::string line; std::getline(sockets, line);) {
    std::istringstream words(line);
    std::string number, references, protocol, flags, type, state, inode, path;
    words >> number >> references >> protocol >> flags >> type >> state >> inode >> std::ws;
    std::getline(words, path);
    if (path == socket.string() && std::strtoul(flags.c_str(), nullptr, 16) & 0x10000 /* SO_ACCEPTCON */) return true;
  }
  return false;
}

pid_t start_gpu_host(const BootOptions& o, const RunFiles& run, const fs::path& logs) {
  const fs::path home = gpu_cache(o);
  fs::create_directories(home / "tmp");
  std::vector<std::string> env{"HOME=" + home.string(), "TMPDIR=" + (home / "tmp").string(),
                               // Its allocator gives freed memory back after a second.
                               "_RJEM_MALLOC_CONF=background_thread:true,dirty_decay_ms:1000,muzzy_decay_ms:0"};
  if (!o.gpu.empty()) env.push_back("MESA_VK_DEVICE_SELECT=" + o.gpu);
  // macOS draws into the screen and samples it again many times a picture; without colour compression a Radeon in the
  // processor need not decompress it each time (x86Sim measured 6.0 ms for 7.4).
  if (!getenv("RADV_DEBUG")) env.push_back("RADV_DEBUG=nodcc");
  const int log = open_log(logs / "gpu-host.log");
  const pid_t child = start_helper({o.gpu_host, "-v", run.gpu()}, env, log);
  close(log);
  for (int i = 0; !listening(run.gpu()); ++i) {
    int status;
    const bool ended = waitpid(child, &status, WNOHANG) == child;
    if (ended || i == 600) {
      if (!ended) kill(child, SIGKILL);
      throw std::runtime_error("macOS cannot use this computer's graphics; see " + (logs / "gpu-host.log").string());
    }
    std::this_thread::sleep_for(100ms);
  }
  return child;
}

// russet-window, whose output says what the user wants. Started first of all, so that there is something to see.
struct WindowProcess {
  using Clock = std::chrono::steady_clock;
  pid_t pid = 0;
  int words = -1;
  std::string held;
  std::optional<Clock::time_point> heard;  // none before its first word: a desktop may take long to show it

  void start(const BootOptions& o, const fs::path& logs) {
    heard.reset();
    held.clear();
    std::vector<std::string> args{o.window, "--machine", o.machine};
    args.insert(args.end(), o.window_options.begin(), o.window_options.end());
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0) fail("pipe");
    const int log = open_log(logs / "window.log");
    pid = start_helper(args, {}, log, ends[1]);
    close(log);
    close(ends[1]);
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    words = ends[0];
  }

  // "close", "kill", "gone" once when it has ended, or nothing
  std::string next() {
    if (words < 0) return "";
    char buffer[64];
    const ssize_t n = read(words, buffer, sizeof buffer);
    if (n > 0) held.append(buffer, static_cast<size_t>(n));
    if (const size_t line = held.find('\n'); line != std::string::npos) {
      const std::string word = held.substr(0, line);
      held.erase(0, line + 1);
      heard = Clock::now();
      return word == "here" ? "" : word;
    }
    if (n != 0) return "";
    close(words);
    words = -1;
    return "gone";
  }

  // A window that hangs keeps the keyboard; the desktop takes it back when the window goes.
  bool hangs() const { return words >= 0 && heard && Clock::now() - *heard > std::chrono::seconds(8); }

  void end() {
    if (words >= 0) close(words);
    words = -1;
    if (pid <= 0) return;
    kill(pid, SIGTERM);
    for (int i = 0; i < 20; ++i) {
      if (waitpid(pid, nullptr, WNOHANG) != 0) {
        pid = 0;
        return;
      }
      std::this_thread::sleep_for(50ms);
    }
    kill(pid, SIGKILL);
    waitpid(pid, nullptr, 0);
    pid = 0;
  }
  ~WindowProcess() { end(); }
};

// Whether macOS could be asked
bool ask_to_shut_down(const fs::path& root) {
  const int s = connect_to(root / kShutdownSocket);
  if (s < 0) return false;
  close(s);
  return true;
}

// Saved translations on large pages, in memory that goes with the machine
void huge_pages(const fs::path& machine) {
  const fs::path at = machine / "code";
  fs::create_directories(at);
  if (mount("russet-code", at.c_str(), "tmpfs", MS_NOSUID | MS_NODEV, "huge=advise,size=1g,mode=700") != 0) return;
  setenv("X86SIM_A64_AOT_HUGE", "1", 1);
  setenv("X86SIM_A64_AOT_HUGE_DIR", at.c_str(), 1);
  setenv("X86SIM_A64_AOT_HUGE_FG", "1", 1);
}

std::vector<std::string> icore_arguments(const BootOptions& o, const RunFiles& run, const fs::path& root) {
  std::vector<std::string> args{o.icore, "--root", root, "--panel-port", "0", "--panel-ring", run.frames(),
                                "--panel-socket", run.panel(), "--audio-socket", run.audio(), "--battery-socket",
                                run.battery(), "--refresh", "60",
                                // No busy waiting for messages, which phones' slow cores want
                                "--rcv-spin", "0"};
  std::vector<std::string> environment;
  if (o.gpu_host.empty()) {
    environment = {"CA_DISABLE_ASYNCHRONOUS=1"};
  } else {
    args.insert(args.end(), {"--gpu", run.gpu(), "--gpu-not", "cameracaptured"});
    // Blurs as render passes, not compute kernels, and SwiftUI on the GPU
    environment = {"CA_DISABLE_COMPUTE_BLUR=1",           "CA_DISABLE_BACKDROP_COMPUTE=1",
                   "CA_DISABLE_COMPUTE_COPY_BASE_MIP=1", "CA_DISABLE_COMPUTE_DOWNSAMPLE_BLUR=1",
                   "RB_DISABLE_GPU=0",                   "CA_DISABLE_GENERIC_SHADERS=1"};
  }
  for (const auto& e : environment) args.insert(args.end(), {"--system-env", e});
  const fs::path code = o.cache / (o.gpu_host.empty() ? "code-cpu" : "code-gpu");
  fs::create_directories(code);
  args.insert(args.end(), {"--jit-cache", code});
  args.insert(args.end(), o.icore_options.begin(), o.icore_options.end());
  args.push_back("/sbin/launchd");
  return args;
}

}  // namespace

void limit_memory(unsigned megabytes, char** argv) {
  if (getenv("RUSSET_SCOPE")) return;
  setenv("RUSSET_SCOPE", "1", 1);
  const char* runtime = getenv("XDG_RUNTIME_DIR");
  if (!runtime || !fs::exists(fs::path(runtime) / "systemd/private")) return;
  if (!megabytes) {
    const unsigned total = static_cast<unsigned>(sysconf(_SC_PHYS_PAGES) / 1024 * sysconf(_SC_PAGESIZE) / 1024);
    megabytes = total - std::max(total * 3 / 10, 3072u);
  }
  // Of the swap that is free, half stays for the other programs: with none left, the whole desktop would stall.
  unsigned swap_free = 0;
  std::ifstream meminfo("/proc/meminfo");
  for (std::string name; meminfo >> name;)
    if (name == "SwapFree:" && meminfo >> swap_free) break;
  const unsigned swap_most = std::min(megabytes / 3, swap_free / 1024 / 2);
  const std::string self = fs::read_symlink("/proc/self/exe"), most = "MemoryMax=" + std::to_string(megabytes) + "M",
                    swap = "MemorySwapMax=" + std::to_string(swap_most) + "M", unit = "--unit=russet-" + std::to_string(getpid());
  std::vector<const char*> args{"systemd-run", "--user", "--scope", "--quiet", "--collect", unit.c_str(), "-p", most.c_str(),
                                "-p", swap.c_str(), "-p", "OOMPolicy=continue", "--", self.c_str()};
  for (char** a = argv + 1; *a; ++a) args.push_back(*a);
  args.push_back(nullptr);
  execvp(args[0], const_cast<char**>(args.data()));  // none there: goes on without a limit
}

int boot(const BootOptions& given) {
  BootOptions o = given;
  o.system = fs::canonical(o.system);
  fs::create_directories(o.machine);
  fs::permissions(o.machine, fs::perms::owner_all);
  o.machine = fs::canonical(o.machine);
  fs::create_directories(o.cache);
  o.cache = fs::canonical(o.cache);
  const RunFiles run{o.machine / "run"};
  if (run.battery().string().size() > 107)
    throw std::runtime_error("the machine's folder has too long a name for Linux's sockets: " + o.machine.string());
  const FolderLock lock(o.machine);
  const MachinePaths paths{o.system / "root", o.machine};
  const fs::path logs = o.machine / "logs";
  // What an earlier start left that did not end in order; iCore would wait on its shared memory for ever.
  remove_tree(o.machine / ".ikernel-shm");
  remove_tree(run.folder);
  fs::remove(o.machine / "ikernel.reboot");
  fs::create_directories(run.folder);
  fs::create_directories(logs);

  struct sigaction act{};
  act.sa_handler = on_stop;
  for (const int n : {SIGTERM, SIGINT, SIGHUP}) sigaction(n, &act, nullptr);

  Starting starting{seconds_now(), ""};
  const auto step = [&](const char* what) {
    starting.step = what;
    write_starting(run.starting(), starting);
  };
  step("Preparing macOS's files");
  WindowProcess window;
  if (!o.window.empty()) window.start(o, logs);

  const int log = open_log(logs / "prepare.log");
  const int in_use = share_system(o, log);
  enter_machine(paths);
  prepare(o, paths.root(), log);
  close(log);
  huge_pages(o.machine);

  // iCore's records of macOS's processes
  const fs::path records = run.folder / "processes";
  for (const char* d : {"jetsam", "suspended", "exe", "pid", "tmp"}) fs::create_directories(records / d);
  setenv("IDROID_JETSAM_DIR", records.c_str(), 1);
  setenv("IDROID_JIT_CACHE_TRAINER", "WindowServer", 1);
  setenv("IDROID_JIT_UNION", "1", 1);
  setenv("RUSSET_END_IDLE", "1", 1);
  // Less memory lost to fragments: some 300 MB over all of macOS's processes
  setenv("GLIBC_TUNABLES", "glibc.malloc.arena_max=2:glibc.malloc.trim_threshold=131072:glibc.malloc.mmap_threshold=131072", 0);

  if (!o.gpu_host.empty()) step("Starting the graphics");
  const pid_t gpu = o.gpu_host.empty() ? 0 : start_gpu_host(o, run, logs);
  std::atomic<bool> alive = true;
  std::vector<std::thread> links;
  links.emplace_back([&] { publish_network(o.machine, alive); });
  links.emplace_back([&] { serve_battery(run.battery(), alive); });
  if (o.shell) links.emplace_back([&] { forward(run.shell(), paths.root() / kShellSocket, alive); });

  const auto args = icore_arguments(o, run, paths.root());
  std::string problem;
  constexpr auto kPatience = 20s;
  bool closing = false, stopped = false;
  int signals = 0;
  auto until = std::chrono::steady_clock::time_point::max();
  while (!closing) {
    step("Starting macOS");
    const int null = open("/dev/null", O_RDONLY | O_CLOEXEC);
    const int out = open_log(logs / "macos.log");
    const pid_t child = start_in_namespace(args, o.machine, {null, out, out}, true);
    close(null);
    close(out);
    std::fprintf(stderr, "russet-session: macOS starts\n");
    int status = 0;
    while (waitpid(child, &status, WNOHANG) == 0) {
      const std::string word = window.next();
      if (window.hangs()) {
        std::fprintf(stderr, "russet-session: the window hangs and is opened anew\n");
        window.end();
        window.start(o, logs);
      }
      const bool signalled = signals != stop_signals;
      signals = stop_signals;
      bool end = word == "kill" || (closing && signalled) || std::chrono::steady_clock::now() > until;
      if (!closing && (signalled || word == "close" || word == "gone")) {
        closing = true;
        if (word != "close") until = std::chrono::steady_clock::now() + kPatience;
        end = !ask_to_shut_down(paths.root());  // it has not come far enough to be asked
        std::fprintf(stderr, "russet-session: macOS is asked to shut down\n");
      } else if (word == "gone") {
        until = std::chrono::steady_clock::now() + kPatience;
      }
      if (end && !stopped) {
        kill(child, SIGKILL);  // takes process 1 with it, and that all others
        stopped = true;
      }
      std::this_thread::sleep_for(100ms);
    }
    const std::string word = contents(o.machine / "ikernel.reboot");
    fs::remove(o.machine / "ikernel.reboot");
    remove_tree(o.machine / ".ikernel-shm");
    if (stopped) {
      std::fprintf(stderr, "russet-session: macOS was ended\n");
      break;
    }
    // launchd's exit code says it too, should the file be missing
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    if (word.starts_with("restart") || (word.empty() && code == 'R')) {
      std::fprintf(stderr, "russet-session: macOS %s\n", closing ? "shut down" : "restarts");
      starting.since = seconds_now();
      continue;
    }
    if (word.starts_with("halt") || code == 'H') {
      std::fprintf(stderr, "russet-session: macOS shut down\n");
      break;
    }
    problem = "macOS ended unexpectedly (" + std::to_string(code) + "); see " + (logs / "macos.log").string();
    break;
  }

  alive = false;
  for (auto& l : links) l.join();
  if (gpu > 0) {
    kill(gpu, SIGTERM);  // it saves its compiled shaders first
    for (int i = 0; i < 40 && waitpid(gpu, nullptr, WNOHANG) == 0; ++i) std::this_thread::sleep_for(100ms);
    kill(gpu, SIGKILL);
  }
  remove_tree(run.folder);
  close(in_use);
  if (!problem.empty()) throw std::runtime_error(problem);
  return 0;
}

}  // namespace russet
