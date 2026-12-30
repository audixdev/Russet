// SPDX-License-Identifier: GPL-3.0-or-later
// Finds members of a zip archive (an IPSW is one) without reading the rest of it.
#pragma once

#include <cstdint>
#include <stop_token>
#include <string>
#include <vector>

#include "install/firmware.hpp"
#include "install/source.hpp"

namespace russet {

struct ZipMember {
  std::string name;
  bool deflated;
  uint32_t crc;
  uint64_t packed, unpacked;
  uint64_t data;  // where its bytes start in the archive
};

// The wanted members, in their order. Throws InstallError when the archive is damaged, or lacks one of that size.
std::vector<ZipMember> find_members(Source& source, const std::vector<FirmwareMember>& wanted, std::stop_token stop);

}  // namespace russet
