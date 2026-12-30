// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher/updates.hpp"

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStorageInfo>

#include "version.h"

namespace russet {

Installed installed_as(const QString& program, const QString& appimage) {
  if (!appimage.isEmpty()) return Installed::kAppImage;
  return program.startsWith("/nix/store/") ? Installed::kNix : Installed::kOther;
}

std::optional<Release> read_release(const QJsonObject& answer, QString& why) {
  const QString tag = answer["tag_name"].toString();
  const auto version = parse_version(tag.toStdString());
  if (!version) {
    why = "The latest release has no version number Russet understands (" + tag + ").";
    return {};
  }
  Release r;
  r.version = *version;
  r.notes = answer["body"].toString();
  r.page = QUrl(answer["html_url"].toString());
  for (const auto& v : answer["assets"].toArray()) {
    const QJsonObject a = v.toObject();
    if (!a["name"].toString().endsWith("x86_64.AppImage")) continue;
    r.download = QUrl(a["browser_download_url"].toString());
    r.size = a["size"].toInteger();
    const QString digest = a["digest"].toString();
    static const QRegularExpression form("^sha256:[0-9a-f]{64}$");
    if (form.match(digest).hasMatch()) r.sha256 = digest.mid(7).toLatin1();
  }
  if (r.download.isEmpty() || r.size <= 0) {
    why = "Release " + tag + " has no AppImage.";
    return {};
  }
  if (r.sha256.isEmpty()) {
    why = "Release " + tag + " has no checksum for its AppImage, so Russet does not install it.";
    return {};
  }
  return r;
}

Updater::Updater(QObject* parent) : QObject(parent) {}

QNetworkReply* Updater::get(const QUrl& url) {
  QNetworkRequest r(url);
  r.setHeader(QNetworkRequest::UserAgentHeader, "Russet/" RUSSET_VERSION);
  // GitHub sends downloads on to another of its servers; never from https to http.
  r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  r.setTransferTimeout(30000);
  return network_.get(r);
}

void Updater::check() {
  QNetworkReply* reply = get(address);
  connect(reply, &QNetworkReply::finished, this, [this, reply] {
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 404) return emit failed("There is no published release of Russet yet.");
    if (status == 403 || status == 429) return emit failed("GitHub answers no more questions for now. Try again in an hour.");
    if (reply->error() != QNetworkReply::NoError) return emit failed("GitHub could not be reached: " + reply->errorString());
    QString why;
    const auto release = read_release(QJsonDocument::fromJson(reply->readAll()).object(), why);
    if (!release) return emit failed(why);
    if (release->version > current_version()) emit found(*release);
    else emit up_to_date();
  });
}

void Updater::install(const Release& release, const QString& appimage) {
  const QFileInfo old(appimage);
  if (!old.isFile() || !QFileInfo(old.path()).isWritable())
    return emit failed("Russet cannot write to " + old.path() + ", where its AppImage is.");
  if (QStorageInfo(old.path()).bytesAvailable() < release.size + (64 << 20))
    return emit failed("There is not enough free space in " + old.path() + ".");
  const QString part = appimage + ".part";
  auto file = std::make_shared<QFile>(part);
  if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) return emit failed("Russet cannot write " + part + ".");
  auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
  auto wrong = std::make_shared<QString>();

  QNetworkReply* reply = download_ = get(release.download);
  const auto take = [this, reply, file, hash, wrong, release] {
    if (!wrong->isEmpty()) return;
    const QByteArray piece = reply->readAll();
    hash->addData(piece);
    if (file->write(piece) != piece.size()) *wrong = "Writing the download failed: " + file->errorString();
    else if (file->pos() > release.size) *wrong = "The download is larger than the release says. Nothing was changed.";
    if (!wrong->isEmpty()) return reply->abort();
    emit progress(file->pos(), release.size);
  };
  connect(reply, &QNetworkReply::readyRead, this, take);
  connect(reply, &QNetworkReply::finished, this, [=, this] {
    reply->deleteLater();
    if (reply->error() == QNetworkReply::NoError) take();
    const auto give_up = [&](const QString& why) {
      file->close();
      QFile::remove(part);
      emit failed(why);
    };
    if (!wrong->isEmpty()) return give_up(*wrong);
    if (reply->error() == QNetworkReply::OperationCanceledError) return give_up("Cancelled. Nothing was changed.");
    if (reply->error() != QNetworkReply::NoError) return give_up("The download failed: " + reply->errorString());
    if (file->pos() != release.size || hash->result().toHex() != release.sha256)
      return give_up("The download is not what the release says it is. Nothing was changed.");
    file->setPermissions(QFile::permissions(appimage) | QFile::ExeOwner);
    if (!file->flush() || fsync(file->handle()) != 0) return give_up("Writing the download failed.");
    file->close();
    // Two names for the old file, then the new one takes the first: at no time is there none.
    const QByteArray from = QFile::encodeName(part), to = QFile::encodeName(appimage), kept = to + ".old";
    ::unlink(kept.constData());
    if (::link(to.constData(), kept.constData()) != 0 && !QFile::copy(appimage, appimage + ".old"))
      return give_up("The old version could not be kept, so nothing was changed.");
    if (::rename(from.constData(), to.constData()) != 0) return give_up("The new version could not be put in place.");
    emit installed();
  });
}

void Updater::cancel() {
  if (download_) download_->abort();
}

bool roll_back(const QString& appimage) {
  const QByteArray to = QFile::encodeName(appimage), kept = to + ".old";
  return ::rename(kept.constData(), to.constData()) == 0;
}

}  // namespace russet
