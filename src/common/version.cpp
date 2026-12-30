// SPDX-License-Identifier: GPL-3.0-or-later
#include "version.hpp"

#include <charconv>

#include "version.h"

namespace russet {

std::optional<Version> parse_version(std::string_view text) {
  if (text.starts_with('v')) text.remove_prefix(1);
  Version v;
  int* const parts[] = {&v.major, &v.minor, &v.patch};
  const char* p = text.data();
  const char* const end = p + text.size();
  for (int i = 0; i < 3; ++i) {
    if (i > 0) {
      if (p == end || *p != '.') return std::nullopt;
      ++p;
    }
    if (p == end || *p < '0' || *p > '9') return std::nullopt;
    const auto [next, ec] = std::from_chars(p, end, *parts[i]);
    if (ec != std::errc{}) return std::nullopt;
    p = next;
  }
  if (p != end) return std::nullopt;
  return v;
}

Version current_version() { return parse_version(RUSSET_VERSION).value(); }

}  // namespace russet
