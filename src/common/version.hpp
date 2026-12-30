// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string_view>

namespace russet {

struct Version {
  int major = 0, minor = 0, patch = 0;
  auto operator<=>(const Version&) const = default;
};

// This build's version.
Version current_version();

// "1.2.3" or "v1.2.3". Anything else, pre-release suffixes included, is no version.
std::optional<Version> parse_version(std::string_view text);

}  // namespace russet
