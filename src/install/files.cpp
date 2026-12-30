// SPDX-License-Identifier: GPL-3.0-or-later
#include "install/files.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "install/error.hpp"

namespace fs = std::filesystem;

namespace russet {
namespace {

[[noreturn]] void fail(const fs::path& path, int error = errno) {
  throw InstallError(path.string() + ": " + std::strerror(error));
}

fs::path nearest_existing(fs::path path) {
  path = fs::absolute(path);
  std::error_code e;
  while (!fs::exists(path, e) && path.has_parent_path() && path != path.parent_path()) path = path.parent_path();
  return path;
}

void remove_at(int parent, const char* name, dev_t device, const fs::path& shown) {
  struct stat s;
  if (fstatat(parent, name, &s, AT_SYMLINK_NOFOLLOW) != 0) {
    if (errno == ENOENT) return;
    fail(shown);
  }
  if (!S_ISDIR(s.st_mode)) {
    if (unlinkat(parent, name, 0) != 0) fail(shown);
    return;
  }
  if (s.st_dev != device) throw InstallError(shown.string() + " is on another file system: not removed");
  if ((s.st_mode & 0700) != 0700 && fchmodat(parent, name, 0700, 0) != 0) fail(shown);
  const int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) fail(shown);
  DIR* dir = fdopendir(fd);
  try {
    while (const dirent* e = readdir(dir))
      if (std::strcmp(e->d_name, ".") != 0 && std::strcmp(e->d_name, "..") != 0)
        remove_at(fd, e->d_name, device, shown / e->d_name);
  } catch (...) {
    closedir(dir);
    throw;
  }
  closedir(dir);
  if (unlinkat(parent, name, AT_REMOVEDIR) != 0) fail(shown);
}

}  // namespace

uint64_t free_space(const fs::path& path) {
  struct statvfs s;
  if (statvfs(nearest_existing(path).c_str(), &s) != 0) fail(path);
  return static_cast<uint64_t>(s.f_bavail) * s.f_frsize;
}

bool same_file_system(const fs::path& a, const fs::path& b) {
  struct stat x, y;
  if (stat(nearest_existing(a).c_str(), &x) != 0) fail(a);
  if (stat(nearest_existing(b).c_str(), &y) != 0) fail(b);
  return x.st_dev == y.st_dev;
}

std::string folder_problem(const fs::path& path) {
  std::error_code e;
  fs::path there = fs::absolute(path);
  while (!fs::exists(there, e) && there.has_relative_path()) there = there.parent_path();
  if (!fs::is_directory(there, e)) return there.string() + " is not a folder.";
  struct statfs s;
  if (statfs(there.c_str(), &s) != 0) return there.string() + ": " + std::strerror(errno);
  const char* kind = nullptr;
  switch (static_cast<uint32_t>(s.f_type)) {
    case 0x2011bab0: kind = "exFAT"; break;
    case 0x4d44: kind = "FAT"; break;
    case 0x7366746e: case 0x5346544e: kind = "NTFS"; break;
    case 0x65735546: kind = "a FUSE file system (NTFS, for one)"; break;
    case 0x6969: case 0xff534d42: case 0xfe534d42: case 0x517b: kind = "a network folder"; break;
  }
  if (kind)
    return there.string() + " is on " + kind + ", which cannot hold macOS's files. Use a drive with ext4, Btrfs or XFS.";
  if (struct statvfs v; ::statvfs(there.c_str(), &v) == 0 && (v.f_flag & ST_RDONLY)) return there.string() + " is on a drive that is read-only.";
  if (access(there.c_str(), W_OK | X_OK) != 0) return "You may not write to " + there.string() + ".";
  return "";
}

void remove_tree(const fs::path& path) {
  struct stat s;
  if (lstat(path.c_str(), &s) != 0) {
    if (errno == ENOENT) return;
    fail(path);
  }
  remove_at(AT_FDCWD, path.c_str(), s.st_dev, path);
}

void write_file(const fs::path& path, const std::string& text) {
  fs::path part = path;
  part += ".new";
  const int fd = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) fail(part);
  const bool ok = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()) && fsync(fd) == 0;
  const int error = errno;
  close(fd);
  if (!ok) fail(part, error);
  if (rename(part.c_str(), path.c_str()) != 0) fail(path);
}

FolderLock::FolderLock(const fs::path& folder) {
  const fs::path file = folder / ".lock";
  fd_ = open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  if (fd_ < 0) fail(file);
  if (flock(fd_, LOCK_EX | LOCK_NB) != 0) {
    close(fd_);
    throw InstallError(folder.string() + " is in use by another Russet");
  }
}
FolderLock::~FolderLock() { close(fd_); }

}  // namespace russet
