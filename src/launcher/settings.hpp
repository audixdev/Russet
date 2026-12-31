// SPDX-License-Identifier: GPL-3.0-or-later
// The user's choices, in ~/.config/russet/settings.ini. Everything else Russet writes goes into the two folders here.
#pragma once

#include <QString>

namespace russet {

struct Settings {
  QString data_folder;      // macOS, its machine, and what Russet keeps for speed
  QString firmware_folder;  // Apple's files while they are downloaded; empty: in the data folder
  QString installed_in;     // the data folder macOS was installed in: it may be on a drive that is not connected
  QString release_key = "Ctrl+Alt+G";
  bool swap_command_option = false;
  bool sound = true;
  QString gpu;     // "vendor:device"; empty: automatic
  int memory = 0;  // in MB; 0: automatic
  bool check_updates = false;  // look for a new version when Russet opens

  static Settings load();
  void save() const;

  static QString file();
  static QString default_data_folder();

  QString firmware() const { return firmware_folder.isEmpty() ? data_folder + "/firmware" : firmware_folder; }
  QString systems() const { return data_folder + "/systems"; }
  QString machine() const { return data_folder + "/machines/default"; }
  QString cache() const { return data_folder + "/cache"; }
};

// Whether `text` is Ctrl, Shift, Alt or Meta with one more key, joined by +
bool is_release_key(const QString& text);

}  // namespace russet
