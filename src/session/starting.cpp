// SPDX-License-Identifier: GPL-3.0-or-later
#include "session/starting.hpp"

#include <cstdio>
#include <ctime>
#include <exception>
#include <fstream>

#include "install/files.hpp"

namespace russet {

uint64_t seconds_now() {
  timespec t{};
  clock_gettime(CLOCK_BOOTTIME, &t);
  return static_cast<uint64_t>(t.tv_sec);
}

void write_starting(const std::filesystem::path& file, const Starting& s) {
  try {
    write_file(file, std::to_string(s.since) + " " + s.step + "\n");
  } catch (const std::exception& e) {
    std::fprintf(stderr, "russet-session: %s\n", e.what());
  }
}

std::optional<Starting> read_starting(const std::filesystem::path& file) {
  std::ifstream in(file);
  Starting s;
  if (!(in >> s.since >> std::ws) || !std::getline(in, s.step) || s.step.empty()) return {};
  return s;
}

std::string clock_text(uint64_t seconds) {
  const unsigned long long h = seconds / 3600, m = seconds / 60 % 60, s = seconds % 60;
  char text[40];
  if (h) std::snprintf(text, sizeof text, "%llu:%02llu:%02llu", h, m, s);
  else std::snprintf(text, sizeof text, "%llu:%02llu", m, s);
  return text;
}

}  // namespace russet
