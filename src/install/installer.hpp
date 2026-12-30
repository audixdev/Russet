// SPDX-License-Identifier: GPL-3.0-or-later
// Installs macOS from an IPSW into folders the user picks: checks space, downloads what is needed or takes a local
// file, verifies it, and has fwprep unpack it.
//
// Everything goes into one folder of its own, named by the macOS build, in each of the two:
//   <firmware folder>/<id>/   Apple's files, downloaded; a later try goes on with them
//   <system folder>/<id>/     root/ (the prepared system), install.log, and .ready once it is whole
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>

#include "install/firmware.hpp"

namespace russet {

struct InstallOptions {
  std::filesystem::path firmware_folder;
  std::filesystem::path system_folder;
  std::optional<std::filesystem::path> ipsw;  // a local one; else it is downloaded from Apple
  bool keep_download = false;                 // after a successful install
  std::filesystem::path fwprep;               // the program
};

struct Progress {
  enum class Step { kCheck, kDownload, kVerify, kUnpack, kFinish };
  Step step;
  uint64_t done = 0, total = 0;  // bytes; total 0: not known
};
using OnProgress = std::function<void(const Progress&)>;

struct SpaceNeed {
  std::filesystem::path folder;
  uint64_t needed, free;
  bool enough() const { return free >= needed; }
};

class Installer {
 public:
  Installer(const Firmware& firmware, InstallOptions options);

  // What must still be free, by file system: one entry when both folders share one.
  std::vector<SpaceNeed> space_needed() const;
  bool installed() const;
  std::filesystem::path system() const { return system_; }

  // Throws InstallError with a text for the user, or Cancelled.
  void run(const OnProgress& on_progress, std::stop_token stop);

  std::function<uint64_t(const std::filesystem::path&)> free_space;  // replaced by tests

 private:
  void check(std::stop_token stop);
  void download(const OnProgress& on_progress, std::stop_token stop);
  void verify_local(const OnProgress& on_progress, std::stop_token stop);
  void unpack(const OnProgress& on_progress, std::stop_token stop);

  const Firmware& firmware_;
  InstallOptions options_;
  std::filesystem::path download_, system_;
};

// Makes a folder Russet's, by a file in it. Throws InstallError when it holds something else already. Russet removes no
// folder that is not claimed.
void claim(const std::filesystem::path& folder);
bool claimed(const std::filesystem::path& folder);

// Removes an installed macOS, or what is left of a try. Throws InstallError when the folder is none of Russet's.
void uninstall(const std::filesystem::path& system_folder, const Firmware& firmware);

}  // namespace russet
