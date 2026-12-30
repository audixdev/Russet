// SPDX-License-Identifier: GPL-3.0-or-later
// The installed macOS as the launcher sees it: installing, starting and removing it.
#pragma once

#include <QObject>
#include <QProcess>
#include <QSize>
#include <memory>
#include <stop_token>
#include <thread>

#include "install/installer.hpp"
#include "launcher/settings.hpp"

namespace russet {

struct Gpu {
  QString id;  // "vendor:device"
  QString name;
};
QList<Gpu> find_gpus();

// Another program of Russet's: named by a variable while developing, else where the package puts it
QString part(const char* variable, const QString& installed);

bool mac_installed(const Settings& s);
// The user's own files in macOS, beside the installed system
bool machine_exists(const Settings& s);

// macOS's screen for one of the computer's: as many pixels, up to the 4096 that iCore's can have, as WIDTHxHEIGHT@PPI.
// At 220 macOS takes it for a Retina screen, and shows all things at twice the size.
QString panel_for(QSize pixels, double scale);

// Memory that programs could have now, in MB; 0 if unknown
int free_memory();

// Runs russet-session. macOS and all of its programs end with it, and it ends with the launcher.
class Mac : public QObject {
  Q_OBJECT
 public:
  explicit Mac(QObject* parent = nullptr);
  ~Mac() override;
  void start(const Settings& s, const QString& panel = "");
  void stop();  // asks macOS to shut down
  bool running() const { return process_.state() != QProcess::NotRunning; }

 signals:
  void started();
  void ended(const QString& problem);  // empty: macOS shut down

 private:
  QProcess process_;
};

// An installation, on a thread of its own
class InstallJob : public QObject {
  Q_OBJECT
 public:
  explicit InstallJob(QObject* parent = nullptr) : QObject(parent) {}
  ~InstallJob() override;
  void start(const InstallOptions& options);
  void cancel() { stop_.request_stop(); }
  bool running() const { return thread_.joinable(); }

 signals:
  void progress(int step, qulonglong done, qulonglong total);
  void done(const QString& problem, bool cancelled);

 private:
  std::stop_source stop_;
  std::thread thread_;
};

// Removes macOS, and the user's files in it where `machine` says so. An error's text, or empty.
QString remove_mac(const Settings& s, bool machine);
// All that Russet ever wrote, settings included. Only what is Russet's: other files in its folders stay.
QString remove_everything(const Settings& s);

}  // namespace russet
