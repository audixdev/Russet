// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher/settings.hpp"

#include <QDir>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

namespace russet {

QString Settings::file() {
  return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/russet/settings.ini";
}

// In a hidden folder, which desktop search leaves alone: macOS has some 700,000 files.
QString Settings::default_data_folder() {
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/russet";
}

Settings Settings::load() {
  const QSettings in(file(), QSettings::IniFormat);
  Settings s;
  s.data_folder = in.value("data_folder", default_data_folder()).toString();
  s.firmware_folder = in.value("firmware_folder").toString();
  s.installed_in = in.value("installed_in").toString();
  s.release_key = in.value("release_key", s.release_key).toString();
  if (!is_release_key(s.release_key)) s.release_key = Settings{}.release_key;
  s.swap_command_option = in.value("swap_command_option", false).toBool();
  s.sound = in.value("sound", true).toBool();
  s.gpu = in.value("gpu").toString();
  s.memory = in.value("memory", 0).toInt();
  s.check_updates = in.value("check_updates", false).toBool();
  return s;
}

void Settings::save() const {
  QDir().mkpath(QFileInfo(file()).path());
  QSettings out(file(), QSettings::IniFormat);
  out.setValue("data_folder", data_folder);
  out.setValue("firmware_folder", firmware_folder);
  out.setValue("installed_in", installed_in);
  out.setValue("release_key", release_key);
  out.setValue("swap_command_option", swap_command_option);
  out.setValue("sound", sound);
  out.setValue("gpu", gpu);
  out.setValue("memory", memory);
  out.setValue("check_updates", check_updates);
}

bool is_release_key(const QString& text) {
  // Keys whose names russet-window (SDL) and Qt share
  static const QRegularExpression form("^((Ctrl|Shift|Alt|Meta)\\+){1,4}([A-Z0-9]|F([1-9]|1[0-2])|Space|Tab|Home|End|Insert|Delete|Left|Right|Up|Down)$");
  return form.match(text).hasMatch();
}

}  // namespace russet
