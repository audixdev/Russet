// SPDX-License-Identifier: GPL-3.0-or-later
#include "version.hpp"

#include "../check.hpp"

using russet::parse_version;
using russet::Version;

int main() {
  CHECK(parse_version("1.2.3") == (Version{1, 2, 3}));
  CHECK(parse_version("v0.10.0") == (Version{0, 10, 0}));
  CHECK(*parse_version("0.10.0") > *parse_version("0.9.9"));
  for (const char* bad : {"", "v", "1", "1.2", "1.2.", "1.2.3.4", "1.2.3-rc1", "1.-2.3", " 1.2.3", "99999999999.0.0"})
    CHECK(!parse_version(bad));
  CHECK(russet::current_version() >= (Version{0, 1, 0}));
  return check::result();
}
