// SPDX-License-Identifier: GPL-3.0-or-later
// New versions of Russet. An AppImage can replace itself, when the user says so; a Nix installation is only told how.
// Nothing here knows of macOS's folders.
#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <optional>

#include "version.hpp"

namespace russet {

enum class Installed { kAppImage, kNix, kOther };

// From the program's own path and the AppImage's variable
Installed installed_as(const QString& program, const QString& appimage);

struct Release {
  Version version;
  QString notes;
  QUrl page, download;
  qint64 size = 0;
  QByteArray sha256;  // as GitHub has it, in hexadecimal
};

// From GitHub's answer about the latest release: none where it has no AppImage with a checksum. `why` says what is
// missing.
std::optional<Release> read_release(const QJsonObject& answer, QString& why);

class Updater : public QObject {
  Q_OBJECT
 public:
  explicit Updater(QObject* parent = nullptr);

  void check();
  // Downloads beside `appimage`, verifies, and only then puts it in its place; the old one stays as <name>.old.
  void install(const Release& release, const QString& appimage);
  void cancel();

  // Where to ask; tests have a server of their own.
  QUrl address{"https://api.github.com/repos/audixdev/Russet/releases/latest"};

 signals:
  void found(const russet::Release& release);  // newer than this one
  void up_to_date();
  void progress(qint64 done, qint64 total);
  void installed();
  void failed(const QString& why);

 private:
  QNetworkReply* get(const QUrl& url);

  QNetworkAccessManager network_;
  QPointer<QNetworkReply> download_;
};

// Puts <appimage>.old back. False when there is none, or it cannot.
bool roll_back(const QString& appimage);

}  // namespace russet
