// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace russet {

// Free bytes for this user where `path` is, or will be: its nearest parent that exists.
uint64_t free_space(const std::filesystem::path& path);
// Whether both are, or will be, on one file system, and so share their free space.
bool same_file_system(const std::filesystem::path& a, const std::filesystem::path& b);
// Why macOS cannot live in this folder, which need not exist yet: its drive's file system, or no permission. Empty: it can.
std::string folder_problem(const std::filesystem::path& path);
// Removes a folder, with the read-only folders macOS has in it. Follows no link out of it, enters no other file system.
void remove_tree(const std::filesystem::path& path);
// Writes a small file so that it is there whole or not at all.
void write_file(const std::filesystem::path& path, const std::string& text);

// A folder only one Russet at a time works in. Throws InstallError when another has it.
class FolderLock {
 public:
  explicit FolderLock(const std::filesystem::path& folder);
  ~FolderLock();
  FolderLock(const FolderLock&) = delete;
  FolderLock& operator=(const FolderLock&) = delete;

 private:
  int fd_;
};

}  // namespace russet
