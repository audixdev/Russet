// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher/mac.hpp"

#include <signal.h>
#include <sys/prctl.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include "install/error.hpp"
#include "install/files.hpp"

namespace fs = std::filesystem;

namespace russet {
namespace {

fs::path path(const QString& s) { return fs::path(QFile::encodeName(s).toStdString()); }

QString line_of(const QString& file) {
  QFile f(file);
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readLine()).trimmed() : QString();
}

void remove_ours(const fs::path& folder) {
  if (!fs::exists(folder)) return;
  if (!claimed(folder)) throw InstallError(folder.string() + " is not Russet's: not removed");
  remove_tree(folder);
}

}  // namespace

QList<Gpu> find_gpus() {
  QList<Gpu> found;
  const QDir drm("/sys/class/drm");
  for (const QString& card : drm.entryList({"card*"}, QDir::Dirs)) {
    static const QRegularExpression whole("^card[0-9]+$");
    if (!whole.match(card).hasMatch()) continue;
    const QString at = drm.filePath(card) + "/device/", vendor = line_of(at + "vendor").mid(2), device = line_of(at + "device").mid(2);
    if (vendor.isEmpty() || device.isEmpty()) continue;
    const QString maker = vendor == "10de" ? "NVIDIA" : vendor == "1002" ? "AMD" : vendor == "8086" ? "Intel" : vendor;
    found.append({vendor + ":" + device, maker + " (" + vendor + ":" + device + ")"});
  }
  return found;
}

QString part(const char* variable, const QString& installed) {
  const QString p = qEnvironmentVariable(variable);
  return p.isEmpty() ? QDir::cleanPath(QCoreApplication::applicationDirPath() + "/" + installed) : p;
}

bool mac_installed(const Settings& s) {
  return QFile::exists(s.systems() + "/" + QString::fromStdString(supported_firmware().id()) + "/.ready");
}

bool machine_exists(const Settings& s) { return QFile::exists(s.machine()); }

Mac::Mac(QObject* parent) : QObject(parent) {
  process_.setStandardInputFile(QProcess::nullDevice());
  process_.setProcessChannelMode(QProcess::MergedChannels);
  const pid_t launcher = getpid();
  process_.setChildProcessModifier([launcher] {
    prctl(PR_SET_PDEATHSIG, SIGTERM);  // kept when russet-session starts itself anew with a memory limit
    if (getppid() != launcher) _exit(126);
  });
  connect(&process_, &QProcess::started, this, &Mac::started);
  connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) emit ended("russet-session could not be started: " + process_.errorString());
  });
  connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus how) {
    const QString said = QString::fromUtf8(process_.readAll()).trimmed();
    if (how == QProcess::NormalExit && code == 0) return emit ended("");
    const QString last = said.section('\n', -1);
    emit ended(last.isEmpty() ? QString("russet-session ended unexpectedly (%1).").arg(code) : last.section("russet-session: ", -1));
  });
}

Mac::~Mac() {
  disconnect(&process_, nullptr, this, nullptr);
  if (!running()) return;
  process_.terminate();
  if (process_.waitForFinished(40000)) return;
  process_.kill();
  process_.waitForFinished(5000);
}

QString panel_for(QSize pixels, double scale) {
  if (pixels.width() > 4096 || pixels.height() > 4096) pixels.scale(4096, 4096, Qt::KeepAspectRatio);
  if (pixels.width() < 640 || pixels.height() < 480) return "";
  return QString("%1x%2@%3").arg(pixels.width() & ~1).arg(pixels.height() & ~1).arg(scale >= 1.5 ? 220 : 120);
}

int free_memory() {
  QFile f("/proc/meminfo");
  if (!f.open(QFile::ReadOnly)) return 0;
  for (const QByteArray& line : f.readAll().split('\n'))
    if (line.startsWith("MemAvailable:")) return line.simplified().split(' ').value(1).toInt() / 1024;
  return 0;
}

void Mac::start(const Settings& s, const QString& panel) {
  if (running()) return;
  QStringList a{"start",     "--system",  s.systems() + "/" + QString::fromStdString(supported_firmware().id()),
                "--machine", s.machine(), "--cache", s.cache(), "--window", "--window-option", "--release-key",
                "--window-option", s.release_key};
  if (s.swap_command_option) a << "--window-option" << "--swap-command-option";
  if (!s.sound) a << "--window-option" << "--no-sound";
  if (!s.gpu.isEmpty()) a << "--gpu" << s.gpu;
  if (!panel.isEmpty()) a << "--icore-option" << "--panel" << "--icore-option" << panel;
  if (s.memory > 0) a << "--memory" << QString::number(s.memory);
  try {
    claim(path(s.machine()));
    claim(path(s.cache()));
  } catch (const std::exception& e) {
    return emit ended(QString::fromUtf8(e.what()));
  }
  process_.start(part("RUSSET_SESSION", "russet-session"), a);
}

void Mac::stop() { process_.terminate(); }

InstallJob::~InstallJob() {
  cancel();
  if (thread_.joinable()) thread_.join();
}

void InstallJob::start(const InstallOptions& options) {
  if (thread_.joinable()) return;
  stop_ = {};
  thread_ = std::thread([this, options, stop = stop_.get_token()] {
    QString problem;
    bool cancelled = false;
    try {
      auto last = std::chrono::steady_clock::time_point();
      auto step = Progress::Step::kFinish;
      Installer(supported_firmware(), options).run([&](const Progress& p) {
        const auto now = std::chrono::steady_clock::now();
        if (p.step == step && now - last < std::chrono::milliseconds(200)) return;
        step = p.step;
        last = now;
        emit progress(static_cast<int>(p.step), p.done, p.total);
      }, stop);
    } catch (const Cancelled&) {
      cancelled = true;
    } catch (const std::exception& e) {
      problem = QString::fromUtf8(e.what());
    }
    QMetaObject::invokeMethod(this, [this, problem, cancelled] {
      thread_.join();
      emit done(problem, cancelled);
    }, Qt::QueuedConnection);
  });
}

QString remove_mac(const Settings& s, bool machine) {
  try {
    if (machine && machine_exists(s)) {
      const FolderLock lock(path(s.machine()));  // throws while it runs
      remove_ours(path(s.machine()));
    }
    const fs::path system = path(s.systems()) / supported_firmware().id();
    if (fs::exists(system)) uninstall(path(s.systems()), supported_firmware());
  } catch (const std::exception& e) {
    return QString::fromUtf8(e.what());
  }
  return "";
}

QString remove_everything(const Settings& s) {
  if (const QString e = remove_mac(s, true); !e.isEmpty()) return e;
  try {
    remove_ours(path(s.cache()));
    remove_ours(path(s.firmware()) / supported_firmware().id());
  } catch (const std::exception& e) {
    return QString::fromUtf8(e.what());
  }
  // Folders that are empty now
  for (const QString& d : {s.machine().section('/', 0, -2), s.systems(), s.firmware(), s.data_folder}) QDir().rmdir(d);
  QFile::remove(Settings::file());
  QDir().rmdir(QFileInfo(Settings::file()).path());
  return "";
}

}  // namespace russet
