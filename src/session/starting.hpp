// SPDX-License-Identifier: GPL-3.0-or-later
// How far a starting macOS has come: russet-session writes it into the machine's run folder, russet-window shows it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace russet {

struct Starting {
  uint64_t since = 0;  // when this start began, by seconds_now()
  std::string step;
  bool operator==(const Starting&) const = default;
};

// Of a clock all of the computer's programs share, and that nobody sets
uint64_t seconds_now();

void write_starting(const std::filesystem::path& file, const Starting& s);  // not writing it is no reason to stop
std::optional<Starting> read_starting(const std::filesystem::path& file);

// "0:07", "12:30", "1:00:05"
std::string clock_text(uint64_t seconds);

}  // namespace russet
