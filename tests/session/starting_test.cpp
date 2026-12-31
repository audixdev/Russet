// SPDX-License-Identifier: GPL-3.0-or-later
// What russet-session tells russet-window of macOS's start.
#include "session/starting.hpp"

#include <unistd.h>

#include <fstream>

#include "check.hpp"

using namespace russet;

int main() {
  CHECK(clock_text(0) == "0:00");
  CHECK(clock_text(67) == "1:07");
  CHECK(clock_text(3605) == "1:00:05");
  char folder[] = "/tmp/russet-starting-XXXXXX";
  if (!mkdtemp(folder)) return 1;
  const std::filesystem::path file = std::filesystem::path(folder) / "starting";
  CHECK(!read_starting(file));
  write_starting(file, {42, "Preparing macOS's files"});
  CHECK(read_starting(file) == (Starting{42, "Preparing macOS's files"}));
  for (const char* bad : {"", "42", "42 \n", "words"}) {
    std::ofstream(file) << bad;
    CHECK(!read_starting(file));
  }
  write_starting("/no/such/folder/starting", {1, "x"});  // goes on
  std::filesystem::remove_all(folder);
  return check::result();
}
