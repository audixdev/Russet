// SPDX-License-Identifier: GPL-3.0-or-later
// russet-session: starts an installed macOS, runs one program of it, or opens a shell in a running one.
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <string>
#include <vector>

#include "install/files.hpp"
#include "session/boot.hpp"
#include "session/links.hpp"
#include "session/namespace.hpp"

namespace fs = std::filesystem;
using namespace russet;

namespace {

int usage() {
  std::fputs(
      "usage: russet-session start --system FOLDER --machine FOLDER --cache FOLDER [--gpu VENDOR:DEVICE | --no-gpu]\n"
      "                            [--memory MEGABYTES] [--shell] [--window [--window-option WORD]...]\n"
      "                            [--icore-option WORD]...\n"
      "       russet-session shell --machine FOLDER [COMMAND]\n"
      "       russet-session run --system FOLDER --machine FOLDER [--icore-option WORD]... [--] PROGRAM [ARGUMENT]...\n"
      "\n"
      "start  starts macOS and ends when it has shut down. Ctrl+C or SIGTERM has it shut down, a second one ends it.\n"
      "shell  opens macOS's shell as its administrator, or runs COMMAND in it, in a macOS started with --shell.\n"
      "run    runs one macOS program, given by its path in macOS, without starting the rest of macOS. Its input and\n"
      "       output are this command's, and so is its exit code.\n"
      "\n"
      "FOLDER of --system is what russet-install made (…/macOS-…); that of --machine takes what macOS writes; that of\n"
      "--cache keeps translated programs, and may be deleted while no macOS runs.\n",
      stderr);
  return 2;
}

// A part of Russet: named by a variable while developing, else where it is installed
fs::path part(const char* variable, const char* installed) {
  const char* p = std::getenv(variable);
  const fs::path found =
      p ? fs::path(p) : fs::read_symlink("/proc/self/exe").parent_path().parent_path() / "libexec/russet" / installed;
  if (!fs::exists(found)) throw std::runtime_error("a part of Russet is missing: " + found.string());
  return fs::canonical(found);
}

struct Arguments {
  std::map<std::string, std::string> values;
  std::vector<std::string> icore_options, window_options, rest;
  bool ok = true;
  std::string operator[](const std::string& name) const {
    const auto i = values.find(name);
    return i == values.end() ? "" : i->second;
  }
  bool has(const std::string& name) const { return values.contains(name); }
};

Arguments parse(int argc, char** argv, const std::vector<std::string>& valued, const std::vector<std::string>& flags) {
  Arguments out;
  const auto in = [](const auto& list, const std::string& a) { return std::find(list.begin(), list.end(), a) != list.end(); };
  for (int i = 2; i < argc; ++i) {
    const std::string a = argv[i];
    if (in(valued, a) && i + 1 < argc) {
      if (a == "--icore-option") out.icore_options.push_back(argv[++i]);
      else if (a == "--window-option") out.window_options.push_back(argv[++i]);
      else out.values[a] = argv[++i];
    } else if (in(flags, a)) {
      out.values[a] = "";
    } else {
      if (a == "--") ++i;
      else if (a.starts_with("-")) out.ok = false;
      out.rest.assign(argv + i, argv + argc);
      break;
    }
  }
  return out;
}

void check_installed(const fs::path& system) {
  if (!fs::exists(system / ".ready")) throw std::runtime_error("no macOS is installed in " + system.string());
}

int run(const Arguments& a) {
  if (a["--system"].empty() || a["--machine"].empty() || a.rest.empty()) return usage();
  fs::path system = a["--system"], machine = a["--machine"];
  check_installed(system);
  const fs::path icore = part("RUSSET_ICORE", "icore");
  fs::create_directories(machine);
  machine = fs::canonical(machine);
  const FolderLock lock(machine);
  const MachinePaths paths{fs::canonical(system) / "root", machine};
  enter_machine(paths);

  std::vector<std::string> args{icore, "--root", paths.root(), "--panel-port", "0"};
  args.insert(args.end(), a.icore_options.begin(), a.icore_options.end());
  args.insert(args.end(), a.rest.begin(), a.rest.end());
  // Ctrl+C reaches the program itself, by the terminal; this waits for what it makes of it.
  signal(SIGINT, SIG_IGN);
  signal(SIGQUIT, SIG_IGN);
  const pid_t child = start_in_namespace(args, machine, {0, 1, 2}, false);
  int status = 0;
  while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

int start(const Arguments& a, char** argv) {
  if (a["--system"].empty() || a["--machine"].empty() || a["--cache"].empty() || !a.rest.empty()) return usage();
  check_installed(a["--system"]);
  limit_memory(static_cast<unsigned>(std::strtoul(a["--memory"].c_str(), nullptr, 10)), argv);
  BootOptions o;
  o.system = a["--system"];
  o.machine = a["--machine"];
  o.cache = a["--cache"];
  o.icore = part("RUSSET_ICORE", "icore");
  o.fwprep = part("RUSSET_FWPREP", "fwprep");
  o.guest_tools = part("RUSSET_GUEST_TOOLS", "guest-tools");
  if (!a.has("--no-gpu")) o.gpu_host = part("RUSSET_GPU_HOST", "gpu/bin/gpu-host");
  o.gpu = a["--gpu"];
  o.shell = a.has("--shell");
  if (a.has("--window")) o.window = part("RUSSET_WINDOW", "window");
  o.window_options = a.window_options;
  o.icore_options = a.icore_options;
  return boot(o);
}

bool send_all(int s, const std::string& text) {
  for (size_t at = 0; at < text.size();) {
    const ssize_t n = send(s, text.data() + at, text.size() - at, MSG_NOSIGNAL);
    if (n <= 0) return false;
    at += static_cast<size_t>(n);
  }
  return true;
}

int terminal(int s) {
  termios old{};
  if (tcgetattr(0, &old) != 0) throw std::runtime_error("without a COMMAND this needs a terminal");
  winsize size{};
  ioctl(0, TIOCGWINSZ, &size);
  send_all(s, "terminal\n stty rows " + std::to_string(size.ws_row) + " cols " + std::to_string(size.ws_col) + "; clear\n");
  termios raw = old;
  cfmakeraw(&raw);
  tcsetattr(0, TCSANOW, &raw);
  char buffer[4096];
  pollfd p[2] = {{0, POLLIN, 0}, {s, POLLIN, 0}};
  while (poll(p, 2, -1) > 0 || errno == EINTR) {
    if (p[1].revents) {
      const ssize_t n = recv(s, buffer, sizeof buffer, 0);
      if (n <= 0 || write(1, buffer, static_cast<size_t>(n)) != n) break;
    }
    if (p[0].revents) {
      const ssize_t n = read(0, buffer, sizeof buffer);
      if (n <= 0 || !send_all(s, {buffer, static_cast<size_t>(n)})) break;
    }
  }
  tcsetattr(0, TCSANOW, &old);
  return 0;
}

int shell(const Arguments& a) {
  if (a["--machine"].empty()) return usage();
  const int s = connect_to(RunFiles{fs::path(a["--machine"]) / "run"}.shell());
  if (s < 0) throw std::runtime_error("no macOS with --shell runs in " + a["--machine"]);
  if (a.rest.empty()) return terminal(s);

  std::string command;
  for (const auto& w : a.rest) command += (command.empty() ? "" : " ") + w;
  // The shell's last words are the command's exit code.
  static const std::string mark = "\nrusset-exit ";
  send_all(s, "commands\n(\n" + command + "\n) </dev/null\nprintf '\\nrusset-exit %d' $?\n");
  shutdown(s, SHUT_WR);
  std::string held;
  char buffer[4096];
  for (ssize_t n; (n = recv(s, buffer, sizeof buffer, 0)) > 0;) {
    held.append(buffer, static_cast<size_t>(n));
    const size_t keep = std::min<size_t>(held.size(), mark.size() + 4);
    std::fwrite(held.data(), 1, held.size() - keep, stdout);
    std::fflush(stdout);
    held.erase(0, held.size() - keep);
  }
  const size_t at = held.rfind(mark);
  std::fwrite(held.data(), 1, std::min(at, held.size()), stdout);
  if (at == std::string::npos) throw std::runtime_error("macOS closed the shell before the command ended");
  return std::atoi(held.c_str() + at + mark.size());
}

}  // namespace

int main(int argc, char** argv) try {
  const std::string command = argc > 1 ? argv[1] : "";
  if (command == "run") {
    const Arguments a = parse(argc, argv, {"--system", "--machine", "--icore-option"}, {});
    return a.ok ? run(a) : usage();
  }
  if (command == "start") {
    const Arguments a = parse(argc, argv, {"--system", "--machine", "--cache", "--gpu", "--memory", "--icore-option", "--window-option"},
                              {"--no-gpu", "--shell", "--window"});
    return a.ok ? start(a, argv) : usage();
  }
  if (command == "shell") {
    const Arguments a = parse(argc, argv, {"--machine"}, {});
    return a.ok ? shell(a) : usage();
  }
  return usage();
} catch (const std::exception& e) {
  std::fprintf(stderr, "russet-session: %s\n", e.what());
  return 125;
}
