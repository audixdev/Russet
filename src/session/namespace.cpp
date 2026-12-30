// SPDX-License-Identifier: GPL-3.0-or-later
// Follows x86Sim's tools/launcher/core/src/retail/run.rs (GPL-3.0-or-later).
#include "session/namespace.hpp"

#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/personality.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>

namespace fs = std::filesystem;

namespace russet {
namespace {

[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what + ": " + std::strerror(errno)); }

void put(const char* file, const std::string& text) {
  const int fd = open(file, O_WRONLY | O_CLOEXEC);
  const bool ok = fd >= 0 && write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
  const int error = errno;
  if (fd >= 0) close(fd);
  errno = error;
  if (!ok) fail(file);
}

// A path in overlayfs's options, which are split at commas, and its lower folders at colons
std::string escaped(const fs::path& p) {
  std::string out;
  for (const char c : p.string()) {
    if (c == '\\' || c == ',' || c == ':') out += '\\';
    out += c;
  }
  return out;
}

[[noreturn]] void end_as(int status) { _exit(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status)); }

}  // namespace

void enter_machine(const MachinePaths& paths) {
  for (const auto& p : {paths.upper(), paths.work(), paths.root()}) fs::create_directories(p);
  const uid_t uid = getuid();
  const gid_t gid = getgid();
  if (unshare(CLONE_NEWUSER | CLONE_NEWNS) != 0)
    fail("this system does not let programs make namespaces (user.max_user_namespaces, or AppArmor)");
  put("/proc/self/setgroups", "deny");
  put("/proc/self/uid_map", std::to_string(uid) + " " + std::to_string(uid) + " 1");
  put("/proc/self/gid_map", std::to_string(gid) + " " + std::to_string(gid) + " 1");
  if (mount("none", "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0) fail("making mounts private");
  const std::string options = "lowerdir=" + escaped(paths.system) + ",upperdir=" + escaped(paths.upper()) +
                              ",workdir=" + escaped(paths.work()) + ",userxattr";
  if (mount("overlay", paths.root().c_str(), "overlay", 0, options.c_str()) != 0) fail("mounting the machine's files");
}

pid_t start_in_namespace(const std::vector<std::string>& args, const fs::path& folder, Output io, bool first) {
  std::vector<char*> argv;
  for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  const pid_t outer = getpid();
  // From here on only what is safe after a fork
  const pid_t middle = fork();
  if (middle < 0) fail("fork");
  if (middle > 0) return middle;

  prctl(PR_SET_PDEATHSIG, SIGKILL);
  if (getppid() != outer || unshare(CLONE_NEWPID | CLONE_NEWNS) != 0) _exit(120);
  const pid_t inner = fork();
  if (inner < 0) _exit(121);
  if (inner == 0) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, nullptr) != 0) _exit(122);
    if (!first) {
      const pid_t program = fork();
      if (program < 0) _exit(121);
      if (program > 0) {
        syscall(SYS_close_range, 0u, ~0u, 0u);
        for (;;) {
          int status = 0;
          const pid_t ended = wait(&status);  // orphans too, which come to process 1
          if (ended == program || (ended < 0 && errno != EINTR)) end_as(status);
        }
      }
    }
    // Copied out of the way first: one of them may be 0, 1 or 2 itself
    const int in = fcntl(io.in, F_DUPFD_CLOEXEC, 10), out = fcntl(io.out, F_DUPFD_CLOEXEC, 10),
              err = fcntl(io.err, F_DUPFD_CLOEXEC, 10);
    dup2(in, 0);
    dup2(out, 1);
    dup2(err, 2);
    if (chdir(folder.c_str()) != 0) _exit(123);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    for (const int s : {SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGPIPE}) signal(s, SIG_DFL);
    syscall(SYS_close_range, 3u, ~0u, 4u /* CLOSE_RANGE_CLOEXEC */);
    // iCore is static, so its own addresses are fixed; without randomisation the translator's are too, and every
    // process can map the saved translations as they are.
    personality(ADDR_NO_RANDOMIZE);
    execv(argv[0], argv.data());
    _exit(127);
  }
  syscall(SYS_close_range, 0u, ~0u, 0u);
  int status = 0;
  while (waitpid(inner, &status, 0) < 0 && errno == EINTR) {}
  end_as(status);
}

}  // namespace russet
