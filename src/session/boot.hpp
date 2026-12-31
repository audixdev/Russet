// SPDX-License-Identifier: GPL-3.0-or-later
// Starts all of macOS: prepares the machine's files, then runs launchd as process 1 until macOS shuts down.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace russet {

struct BootOptions {
  std::filesystem::path system;   // …/macOS-…, as russet-install made it
  std::filesystem::path machine;  // this machine's folder
  std::filesystem::path icore, fwprep, guest_tools;
  std::filesystem::path gpu_host;  // empty: macOS draws on the processor
  std::string gpu;                 // the GPU to use, "vendor:device" in hexadecimal; empty: gpu-host chooses
  std::filesystem::path cache;     // translated code, kept between starts
  bool shell = false;              // let `russet-session shell` in
  std::filesystem::path window;    // empty: macOS runs without one
  std::vector<std::string> window_options;
  std::vector<std::string> icore_options;
};

// The sockets and files of a running machine, in <machine>/run
struct RunFiles {
  std::filesystem::path folder;
  std::filesystem::path panel() const { return folder / "panel"; }
  std::filesystem::path frames() const { return folder / "frames"; }
  std::filesystem::path audio() const { return folder / "audio"; }
  std::filesystem::path battery() const { return folder / "battery"; }
  std::filesystem::path gpu() const { return folder / "gpu"; }
  std::filesystem::path shell() const { return folder / "shell"; }
  std::filesystem::path starting() const { return folder / "starting"; }  // session/starting.hpp
};

// Starts this program anew in a systemd scope of the user's that holds macOS to `megabytes` of memory (0: all but a
// fifth, and at least 3 GB, of the computer's), so that macOS, not the desktop, pays when it wants more. Returns when it
// already runs in one, or this system has no systemd for users.
void limit_memory(unsigned megabytes, char** argv);

// Returns 0 when macOS has shut down. SIGTERM, SIGINT, SIGHUP and the closing of the window have it shut down; it is
// ended where that takes longer than 20 seconds, or at a second signal. Throws std::runtime_error.
int boot(const BootOptions& options);

}  // namespace russet
