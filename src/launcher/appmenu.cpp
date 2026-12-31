// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher/appmenu.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace russet {
namespace {

QString data(const char* file) { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/" + file; }
QString entry_file() { return data("applications/io.github.audixdev.Russet.desktop"); }
QString icon_file() { return data("icons/hicolor/scalable/apps/io.github.audixdev.Russet.svg"); }

// A value of a desktop file
QString escaped(QString text) { return text.replace('\\', "\\\\").replace('\n', "\\n"); }

// One word of its command: quoted for the command line, then escaped as a value
QString command(QString path) {
  for (const char* c : {"\\", "\"", "`", "$"}) path.replace(QLatin1String(c), QString("\\") + c);
  return escaped("\"" + path.replace('%', "%%") + "\"");
}

QByteArray entry(const QString& appimage) {
  QFile f(":/packaging/io.github.audixdev.Russet.desktop");
  if (!f.open(QFile::ReadOnly)) return {};
  QStringList lines;
  for (const QString& line : QString::fromUtf8(f.readAll()).trimmed().split('\n')) {
    // The desktop hides the entry when TryExec's file is gone.
    if (line.startsWith("Exec=")) lines << "TryExec=" + escaped(appimage) << "Exec=" + command(appimage);
    else if (line.startsWith("Icon=")) lines << "Icon=" + escaped(icon_file());
    else lines << line;
  }
  return lines.join('\n').toUtf8() + "\n";
}

QString put(const QString& file, const QByteArray& what) {
  QSaveFile f(file);
  if (!what.isEmpty() && QDir().mkpath(QFileInfo(file).path()) && f.open(QFile::WriteOnly) && f.write(what) == what.size() && f.commit()) return "";
  return "Russet could not write " + file + ".";
}

}  // namespace

bool in_app_menu(const QString& appimage) {
  QFile f(entry_file());
  return f.open(QFile::ReadOnly) && QString::fromUtf8(f.readAll()).split('\n').contains("Exec=" + command(appimage));
}

QString add_to_app_menu(const QString& appimage) {
  QFile icon(":/packaging/io.github.audixdev.Russet.svg");
  if (const QString e = put(icon_file(), icon.open(QFile::ReadOnly) ? icon.readAll() : QByteArray()); !e.isEmpty()) return e;
  return put(entry_file(), entry(appimage));
}

QString remove_from_app_menu() {
  for (const QString& file : {entry_file(), icon_file()})
    if (QFile::exists(file) && !QFile::remove(file)) return "Russet could not remove " + file + ".";
  return "";
}

}  // namespace russet
