// SPDX-License-Identifier: GPL-3.0-or-later
// Russet among the desktop's apps, for an AppImage, which nothing installs. For this user only.
#pragma once

#include <QString>

namespace russet {

// Whether the entry there starts this AppImage; one that was moved since needs a new one
bool in_app_menu(const QString& appimage);
// Both return what went wrong, or nothing.
QString add_to_app_menu(const QString& appimage);
QString remove_from_app_menu();

}  // namespace russet
