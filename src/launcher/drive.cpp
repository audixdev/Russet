// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher/drive.hpp"

#include <sys/stat.h>
#include <sys/sysmacros.h>

#include <QFile>
#include <QStorageInfo>
#include <algorithm>
#include <fstream>

namespace fs = std::filesystem;

namespace russet {

double usb_speed(const fs::path& device) {
  std::error_code e;
  const fs::path real = fs::canonical(device, e);
  if (e) return 0;
  // What it is made of, for encryption, LVM and RAID: the slowest part counts
  double slowest = 0;
  for (fs::directory_iterator i(real / "slaves", e), end; !e && i != end; i.increment(e))
    if (const double s = usb_speed(i->path()); s > 0) slowest = slowest > 0 ? std::min(slowest, s) : s;
  if (slowest > 0) return slowest;
  // The nearest USB device above it is the drive itself; `speed` is what it and its port agreed on.
  for (fs::path p = real; p.has_relative_path(); p = p.parent_path()) {
    if (!fs::exists(p / "busnum", e)) continue;
    double speed = 0;
    std::ifstream(p / "speed") >> speed;
    return speed;
  }
  return 0;
}

QString slow_drive(const QString& folder) {
  fs::path p = QFile::encodeName(folder).toStdString();
  struct stat s{};
  while (stat(p.c_str(), &s) != 0) {
    if (!p.has_relative_path()) return "";
    p = p.parent_path();
  }
  dev_t device = s.st_dev;
  // Btrfs gives its files a device number that is no drive's
  if (major(device) == 0) {
    if (stat(QStorageInfo(QFile::decodeName(p.c_str())).device().constData(), &s) != 0 || !S_ISBLK(s.st_mode)) return "";
    device = s.st_rdev;
  }
  const double speed = usb_speed("/sys/dev/block/" + std::to_string(major(device)) + ":" + std::to_string(minor(device)));
  if (speed <= 0 || speed > 480) return "";
  return QString("This drive is on a USB 2 connection (%1 Mbit/s), which makes macOS slow. Use a USB 3 port and a USB 3 cable, without a USB 2 hub between.").arg(speed);
}

}  // namespace russet
