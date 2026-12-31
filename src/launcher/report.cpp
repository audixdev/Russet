// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher/report.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QSysInfo>
#include <QUrl>
#include <QVBoxLayout>

#include "launcher/drive.hpp"
#include "launcher/mac.hpp"
#include "launcher/updates.hpp"
#include "version.h"

namespace russet {
namespace {

QString value_in(const QString& file, const QByteArray& name) {
  QFile f(file);
  if (!f.open(QFile::ReadOnly)) return "unknown";
  for (const QByteArray& line : f.readAll().split('\n'))
    if (line.startsWith(name)) return QString::fromUtf8(line.mid(line.indexOf(':') + 1)).simplified();
  return "unknown";
}

QString end_of(const QString& file) {
  constexpr qint64 kMost = 8000;  // the four together fit into an issue on GitHub
  QFile f(file);
  if (!f.open(QFile::ReadOnly)) return "(none)";
  const bool cut = f.size() > kMost;
  if (cut) f.seek(f.size() - kMost);
  QByteArray text = f.read(kMost);
  if (cut) text = text.mid(text.indexOf('\n') + 1);
  return text.trimmed().isEmpty() ? "(empty)" : QString::fromUtf8(text).trimmed();
}

// Through the desktop, whose file manager then runs as always, not among Russet's own libraries and mounts
void open_folder(const QString& folder, QObject* context) {
  const QString url = QUrl::fromLocalFile(folder).toString(QUrl::FullyEncoded);
  auto call = QDBusMessage::createMethodCall("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowFolders");
  call << QStringList{url} << QString();
  auto* answer = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), context);
  QObject::connect(answer, &QDBusPendingCallWatcher::finished, context, [folder](QDBusPendingCallWatcher* w) {
    if (w->isError()) QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    w->deleteLater();
  });
}

}  // namespace

QString logs_folder(const Settings& s) { return s.machine() + "/logs"; }

QString problem_report(const Settings& s, const QString& problem) {
  static constexpr const char* kinds[] = {"AppImage", "Nix", "built from source"};
  QStringList gpus;
  for (const Gpu& g : find_gpus()) gpus << g.name;
  const QString slow = slow_drive(s.data_folder);
  QString out = "Problem: " + problem + "\n\n" +
                "Russet: " RUSSET_VERSION " (" + kinds[static_cast<int>(installed_as(QCoreApplication::applicationFilePath(), qEnvironmentVariable("APPIMAGE")))] + ")\n" +
                "macOS: " + QString::fromStdString(supported_firmware().id()) + "\n" +
                "Linux: " + QSysInfo::prettyProductName() + ", kernel " + QSysInfo::kernelVersion() + "\n" +
                "Desktop: " + qEnvironmentVariable("XDG_CURRENT_DESKTOP", "unknown") + ", " + qEnvironmentVariable("XDG_SESSION_TYPE", "unknown") + "\n" +
                "Processor: " + value_in("/proc/cpuinfo", "model name") + "\n" +
                "Graphics: " + (gpus.isEmpty() ? "unknown" : gpus.join(", ")) + (s.gpu.isEmpty() ? "" : "; chosen: " + s.gpu) + "\n" +
                "Memory: " + value_in("/proc/meminfo", "MemTotal") + ", free now: " + value_in("/proc/meminfo", "MemAvailable") + "\n" +
                "Drive: " + (slow.isEmpty() ? "not on USB 2" : "on USB 2") + "\n";
  for (const char* log : {"prepare", "gpu-host", "window", "macos"})
    out += QString("\n---- The end of %1.log\n%2\n").arg(log, end_of(logs_folder(s) + "/" + log + ".log"));
  // Where the user's name is
  const QString home = QDir::homePath();
  if (home.size() > 1) out.replace(QRegularExpression(QRegularExpression::escape(home) + "(?![\\w.-])"), "~");
  return out;
}

QDialog* problem_window(QWidget* parent, const Settings& s, const QString& problem) {
  auto* d = new QDialog(parent);
  d->setWindowTitle("Russet");
  auto* all = new QVBoxLayout(d);
  all->setSpacing(14);
  auto* top = new QHBoxLayout;
  top->setSpacing(14);
  auto* icon = new QLabel;
  icon->setPixmap(d->style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(48, 48));
  top->addWidget(icon, 0, Qt::AlignTop);
  static const QRegularExpression where("; see /.*$");  // the button has it
  auto* text = new QLabel("macOS did not run as it should.\n\n" + QString(problem).remove(where) +
                          "\n\nThe report has this, your computer's parts and the ends of the logs. Look through it before you post it.");
  text->setObjectName("problem");
  text->setTextFormat(Qt::PlainText);
  text->setTextInteractionFlags(Qt::TextSelectableByMouse);
  text->setWordWrap(true);
  text->setMinimumWidth(380);
  top->addWidget(text, 1);
  all->addLayout(top);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
  auto* logs = buttons->addButton("Open logs", QDialogButtonBox::ActionRole);
  logs->setObjectName("open-logs");
  logs->setEnabled(QFile::exists(logs_folder(s)));
  auto* copy = buttons->addButton("Copy report", QDialogButtonBox::ActionRole);
  copy->setObjectName("copy-report");
  QObject::connect(logs, &QPushButton::clicked, d, [d, s] { open_folder(logs_folder(s), d); });
  QObject::connect(copy, &QPushButton::clicked, d, [copy, s, problem] {
    QGuiApplication::clipboard()->setText(problem_report(s, problem));
    copy->setText("Copied");
  });
  QObject::connect(buttons, &QDialogButtonBox::rejected, d, &QDialog::reject);
  buttons->button(QDialogButtonBox::Close)->setDefault(true);
  all->addWidget(buttons);
  return d;
}

}  // namespace russet
