// SPDX-License-Identifier: GPL-3.0-or-later
// How the drive with macOS is connected: macOS reads its programs from it all the time.
#pragma once

#include <QString>
#include <filesystem>

namespace russet {

// The speed in Mbit/s at which USB carries a block device, given as its folder in /sys, also below encryption or LVM.
// 0: it is not on USB, or that is unknown.
double usb_speed(const std::filesystem::path& device);

// What to tell the user where `folder`, which need not exist yet, is on USB 2 or slower; else empty
QString slow_drive(const QString& folder);

}  // namespace russet
