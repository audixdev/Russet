// SPDX-License-Identifier: GPL-3.0-or-later
// russet-install: the installer on the command line. The launcher has the same behind its screens.
#include <signal.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

#include "install/error.hpp"
#include "install/installer.hpp"

using namespace russet;

namespace {

int usage() {
  std::fputs(
      "usage: russet-install install --system-folder FOLDER (--firmware-folder FOLDER | --ipsw FILE)\n"
      "                              [--keep-download] [--yes]\n"
      "       russet-install remove  --system-folder FOLDER [--yes]\n"
      "\n"
      "install  installs macOS into a folder of its own in the system folder. Without --ipsw it downloads what it\n"
      "         needs from Apple into the firmware folder, going on where an earlier try stopped.\n"
      "remove   removes an installed macOS.\n",
      stderr);
  return 2;
}

bool agreed(const char* question, bool yes) {
  if (yes) return true;
  std::printf("%s [y/N] ", question);
  std::fflush(stdout);
  std::string answer;
  return std::getline(std::cin, answer) && (answer == "y" || answer == "Y" || answer == "yes");
}

std::filesystem::path find_fwprep() {
  if (const char* p = std::getenv("RUSSET_FWPREP")) return p;
  std::error_code e;
  return std::filesystem::read_symlink("/proc/self/exe", e).parent_path().parent_path() / "libexec/russet/fwprep";
}

double gb(uint64_t n) { return static_cast<double>(n) / 1e9; }

void show(const Progress& p) {
  using Clock = std::chrono::steady_clock;
  static Progress::Step step = Progress::Step::kFinish;
  static Clock::time_point last;
  const bool terminal = isatty(1);
  const bool changed = p.step != step;
  if (!changed && Clock::now() - last < std::chrono::milliseconds(terminal ? 250 : 10000)) return;
  if (changed && terminal && step != Progress::Step::kFinish) std::putchar('\n');
  step = p.step;
  last = Clock::now();
  static constexpr const char* kNames[] = {"Checking", "Downloading from Apple", "Verifying", "Unpacking", "Finishing"};
  std::printf("%s%s", terminal ? "\r\x1b[K" : "", kNames[static_cast<int>(p.step)]);
  if (p.total) std::printf(": %.1f of %.1f GB", gb(p.done), gb(p.total));
  if (!terminal) std::putchar('\n');
  std::fflush(stdout);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  const std::string command = argv[1];
  InstallOptions options;
  bool yes = false;
  for (int i = 2; i < argc; ++i) {
    const std::string a = argv[i];
    const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
    if (a == "--yes") yes = true;
    else if (a == "--keep-download") options.keep_download = true;
    else if (a == "--system-folder" || a == "--firmware-folder" || a == "--ipsw") {
      const char* v = value();
      if (!v || !*v) return usage();
      if (a == "--ipsw") options.ipsw = v;
      else (a == "--system-folder" ? options.system_folder : options.firmware_folder) = v;
    } else return usage();
  }
  if (options.system_folder.empty()) return usage();
  const Firmware& firmware = supported_firmware();

  // Ctrl+C, and a request to end, cancel what runs. Blocked here so that every thread leaves them to the one below.
  std::stop_source stop;
  sigset_t signals;
  sigemptyset(&signals);
  for (int s : {SIGINT, SIGTERM, SIGHUP}) sigaddset(&signals, s);

  try {
    if (command == "remove") {
      if (!agreed(("Remove macOS and everything in it from " + options.system_folder.string() + "? This cannot be undone.").c_str(), yes)) return 1;
      uninstall(options.system_folder, firmware);
      std::puts("Removed.");
      return 0;
    }
    if (command != "install" || (options.firmware_folder.empty() == !options.ipsw.has_value())) return usage();
    options.fwprep = find_fwprep();
    Installer installer(firmware, options);
    if (installer.installed()) {
      std::printf("macOS %s is already installed in %s\n", firmware.version.c_str(), installer.system().c_str());
      return 0;
    }
    std::printf("macOS %s (%s)\n", firmware.version.c_str(), firmware.build.c_str());
    for (const auto& need : installer.space_needed())
      std::printf("%s: %.0f GB needed, %.0f GB free\n", need.folder.c_str(), gb(need.needed), gb(need.free));
    if (!options.ipsw) std::printf("%.1f GB from Apple, less what is already in the download folder\n", gb(firmware.download_size()));
    if (!agreed("Install?", yes)) return 1;

    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    std::thread([&stop, signals] {
      int s;
      sigwait(&signals, &s);
      stop.request_stop();
    }).detach();
    installer.run(show, stop.get_token());
    std::printf("\nInstalled in %s\n", installer.system().c_str());
    std::fflush(stdout);
    _exit(0);  // the thread above still waits
  } catch (const Cancelled&) {
    std::fputs("\nCancelled. What was downloaded is kept: install again to go on.\n", stderr);
    _exit(130);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "\nrusset-install: %s\n", e.what());
    _exit(1);
  }
}
