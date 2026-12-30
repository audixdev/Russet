// SPDX-License-Identifier: GPL-3.0-or-later
// An IPSW to read from: a file, or a web address that answers byte ranges.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace russet {

class Source {
 public:
  virtual ~Source() = default;
  virtual uint64_t size() = 0;
  // Bytes [offset, offset + length), handed to `sink` in order, in pieces. Throws InstallError when it cannot give them
  // all, by when `sink` may have had some; Cancelled when `stop` says so.
  using Sink = std::function<void(const char* data, size_t n)>;
  virtual void read(uint64_t offset, uint64_t length, const Sink& sink, std::stop_token stop) = 0;

  std::string read_all(uint64_t offset, uint64_t length, std::stop_token stop);
};

std::unique_ptr<Source> open_file_source(const std::filesystem::path& path);
std::unique_ptr<Source> open_http_source(const std::string& url);

}  // namespace russet
