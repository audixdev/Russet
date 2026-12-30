// SPDX-License-Identifier: GPL-3.0-or-later
// The macOS builds Russet can install.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace russet {

// A file inside the IPSW that the installer needs, with its sizes as the archive holds it and unpacked
struct FirmwareMember {
  std::string name;
  uint64_t packed;
  uint64_t unpacked;
};

struct Firmware {
  std::string version, build;
  std::string device;  // the Mac whose files are used, as fwprep names it
  std::string url;
  uint64_t ipsw_size;
  std::vector<FirmwareMember> members;
  std::string system_image;  // the member fwprep tells this build by
  uint64_t prepared_size;    // what the prepared system takes, about
  uint64_t room_for_use;     // what macOS should find free besides

  // Its folder's name. No comma or colon: overlayfs's options are separated by them.
  std::string id() const { return "macOS-" + version + "_" + build; }
  uint64_t download_size() const {
    uint64_t n = 0;
    for (const auto& m : members) n += m.packed;
    return n;
  }
};

// iCore's patches are made for one build, so there is one.
const Firmware& supported_firmware();

}  // namespace russet
