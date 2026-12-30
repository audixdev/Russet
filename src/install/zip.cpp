// SPDX-License-Identifier: GPL-3.0-or-later
// Follows x86Sim's tools/launcher/core/src/retail/ipsw.rs (GPL-3.0-or-later).
#include "install/zip.hpp"

#include <algorithm>
#include <map>
#include <string_view>

#include "install/error.hpp"

namespace russet {
namespace {

[[noreturn]] void damaged(const char* what) {
  throw InstallError(std::string("not a whole IPSW (") + what + "): it is damaged, cut short, or another kind of file");
}

// Little-endian numbers, checked against the end of the data
template <typename T>
T number(std::string_view data, size_t at) {
  if (at > data.size() || data.size() - at < sizeof(T)) damaged("a record is cut off");
  T value = 0;
  for (size_t i = 0; i < sizeof(T); ++i) value |= static_cast<T>(static_cast<T>(static_cast<uint8_t>(data[at + i])) << (8 * i));
  return value;
}
constexpr auto u16 = number<uint16_t>;
constexpr auto u32 = number<uint32_t>;
constexpr auto u64 = number<uint64_t>;

struct Entry {
  ZipMember member;
  uint64_t header;
  uint16_t method;
};

std::map<std::string, Entry> parse_directory(std::string_view d) {
  std::map<std::string, Entry> out;
  for (size_t p = 0; p < d.size();) {
    if (u32(d, p) != 0x02014b50) damaged("bad directory entry");
    const uint16_t method = u16(d, p + 10);
    const uint32_t crc = u32(d, p + 16);
    uint64_t packed = u32(d, p + 20), unpacked = u32(d, p + 24), header = u32(d, p + 42);
    const size_t name_size = u16(d, p + 28), extra_size = u16(d, p + 30), comment_size = u16(d, p + 32);
    const size_t name_at = p + 46, extra_at = name_at + name_size, end = extra_at + extra_size;
    if (end + comment_size > d.size()) damaged("a directory entry is cut off");
    // zip64: the values whose 32-bit field is all ones, in this order
    for (size_t e = extra_at; e + 4 <= end;) {
      const size_t size = u16(d, e + 2), field_end = e + 4 + size;
      if (field_end > end) break;
      if (u16(d, e) == 1) {
        size_t f = e + 4;
        for (uint64_t* v : {&unpacked, &packed, &header})
          if (*v == 0xffffffff && f + 8 <= field_end) {
            *v = u64(d, f);
            f += 8;
          }
      }
      e = field_end;
    }
    std::string name(d.substr(name_at, name_size));
    ZipMember m{name, method == 8, crc, packed, unpacked, 0};
    if (!out.emplace(name, Entry{std::move(m), header, method}).second) damaged("a file is in it twice");
    p = end + comment_size;
  }
  return out;
}

}  // namespace

std::vector<ZipMember> find_members(Source& source, const std::vector<FirmwareMember>& wanted, std::stop_token stop) {
  const uint64_t total = source.size();
  const uint64_t tail_size = std::min<uint64_t>(total, 65536);
  const std::string tail = source.read_all(total - tail_size, tail_size, stop);
  const size_t at = tail.rfind("PK\x05\x06");
  if (at == std::string::npos) damaged("no directory at its end");
  uint64_t size = u32(tail, at + 12), offset = u32(tail, at + 16);
  if (size == 0xffffffff || offset == 0xffffffff) {
    if (at < 20 || tail.compare(at - 20, 4, "PK\x06\x07") != 0) damaged("no zip64 locator");
    const uint64_t record_at = u64(tail, at - 20 + 8);
    if (record_at > total || total - record_at < 56) damaged("bad zip64 locator");
    const std::string record = source.read_all(record_at, 56, stop);
    if (record.compare(0, 4, "PK\x06\x06") != 0) damaged("bad zip64 record");
    size = u64(record, 40);
    offset = u64(record, 48);
  }
  if (size == 0 || size > 16 << 20 || offset > total || size > total - offset) damaged("bad directory position");
  const auto directory = parse_directory(source.read_all(offset, size, stop));

  std::vector<ZipMember> out;
  for (const auto& w : wanted) {
    const auto found = directory.find(w.name);
    if (found == directory.end())
      throw InstallError("the IPSW has no " + w.name + ": it is for another macOS version or another computer");
    const auto& [member, header, method] = found->second;
    if (member.packed != w.packed || member.unpacked != w.unpacked || (method != 0 && method != 8))
      throw InstallError(w.name + " in the IPSW is not the expected one: it is for another macOS version");
    if (header > total || total - header < 30) damaged("a file starts past its end");
    const std::string local = source.read_all(header, 30, stop);
    if (u32(local, 0) != 0x04034b50) damaged("bad file header");
    ZipMember m = member;
    m.data = header + 30 + u16(local, 26) + u16(local, 28);
    if (m.data > total || m.packed > total - m.data) damaged("a file runs past its end");
    out.push_back(std::move(m));
  }
  return out;
}

}  // namespace russet
