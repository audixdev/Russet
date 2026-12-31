// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher without a screen: settings, updates from a server of the test's own, and what removing removes.
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include "check.hpp"
#include "launcher/window.hpp"

using namespace russet;

namespace {

QByteArray contents(const QString& p) {
  QFile f(p);
  return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(none)");
}
void write(const QString& p, const QByteArray& what) {
  QDir().mkpath(QFileInfo(p).path());
  QFile f(p);
  CHECK(f.open(QIODevice::WriteOnly) && f.write(what) == what.size());
}

// Answers each request with one of its pages
struct Server {
  QTcpServer tcp;
  QMap<QString, QByteArray> pages;
  int asked = 0;
  Server() {
    CHECK(tcp.listen(QHostAddress::LocalHost));
    QObject::connect(&tcp, &QTcpServer::newConnection, [this] {
      QTcpSocket* s = tcp.nextPendingConnection();
      QObject::connect(s, &QTcpSocket::readyRead, [this, s] {
        const QString path = QString::fromLatin1(s->readAll()).section(' ', 1, 1);
        ++asked;
        const bool there = pages.contains(path);
        const QByteArray body = pages.value(path);
        s->write(QByteArray(there ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        s->disconnectFromHost();
      });
    });
  }
  QString at(const QString& path) const { return QString("http://127.0.0.1:%1%2").arg(tcp.serverPort()).arg(path); }
};

struct Outcome {
  std::optional<Release> found;
  bool latest = false, installed = false;
  QString failed;
};

// For looking at: RUSSET_TEST_PICTURES names a folder
void picture(QWidget& w, const char* name) {
  if (const QString to = qEnvironmentVariable("RUSSET_TEST_PICTURES"); !to.isEmpty()) w.grab().save(to + "/" + name + ".png");
}

Outcome wait(Updater& u, auto start) {
  Outcome o;
  QEventLoop loop;
  QObject here;
  QObject::connect(&u, &Updater::found, &here, [&](const Release& r) { o.found = r; loop.quit(); });
  QObject::connect(&u, &Updater::up_to_date, &here, [&] { o.latest = true; loop.quit(); });
  QObject::connect(&u, &Updater::installed, &here, [&] { o.installed = true; loop.quit(); });
  QObject::connect(&u, &Updater::failed, &here, [&](const QString& w) { o.failed = w; loop.quit(); });
  QTimer::singleShot(10000, &loop, &QEventLoop::quit);
  QTimer::singleShot(0, &here, start);
  loop.exec();
  return o;
}

QByteArray release(const QString& tag, const QString& url, const QByteArray& file, bool checksum = true) {
  QJsonObject asset{{"name", "Russet-x86_64.AppImage"}, {"browser_download_url", url}, {"size", file.size()}};
  if (checksum) asset["digest"] = "sha256:" + QString::fromLatin1(QCryptographicHash::hash(file, QCryptographicHash::Sha256).toHex());
  return QJsonDocument(QJsonObject{{"tag_name", tag}, {"body", "Notes"}, {"assets", QJsonArray{asset}}}).toJson();
}

void test_settings() {
  Settings s = Settings::load();
  CHECK(s.release_key == "Ctrl+Alt+G");
  CHECK(s.data_folder == Settings::default_data_folder());
  s.release_key = "Meta+F12";
  s.data_folder = "/some/where";
  s.sound = false;
  s.save();
  const Settings t = Settings::load();
  CHECK(t.release_key == "Meta+F12" && t.data_folder == "/some/where" && !t.sound);
  CHECK(t.firmware() == "/some/where/firmware");
  for (const char* good : {"Ctrl+Alt+G", "Shift+F1", "Ctrl+Shift+Alt+Meta+Space"}) CHECK(is_release_key(good));
  for (const char* bad : {"", "G", "Ctrl", "Ctrl+", "Ctrl+Alt", "Ctrl+G+H", "ctrl+g", "Hyper+G"}) CHECK(!is_release_key(bad));
  QFile::remove(Settings::file());
}

void test_updates(const QString& folder) {
  CHECK(installed_as("/nix/store/x-russet/bin/russet", "") == Installed::kNix);
  CHECK(installed_as("/tmp/.mount_x/usr/bin/russet", "/home/me/Russet.AppImage") == Installed::kAppImage);
  CHECK(installed_as("/home/me/build/russet", "") == Installed::kOther);

  Server server;
  Updater u;
  u.address = QUrl(server.at("/latest"));
  const auto ask = [&] { return wait(u, [&] { u.check(); }); };
  CHECK(ask().failed.contains("no published release"));
  const QByteArray file(3 << 20, 'n');
  const QString url = server.at("/file");
  server.pages["/latest"] = release("v0.0.1", url, file);
  CHECK(ask().latest);
  server.pages["/latest"] = release("v99.0.0", url, file, false);
  CHECK(ask().failed.contains("no checksum"));
  server.pages["/latest"] = "not JSON";
  CHECK(!ask().failed.isEmpty());
  server.pages["/latest"] = release("v99.0.0", url, file);
  const Outcome found = ask();
  CHECK(found.found && found.found->version == (Version{99, 0, 0}));
  if (!found.found) return;

  const QString app = folder + "/Russet.AppImage";
  write(app, "old");
  CHECK(QFile::setPermissions(app, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
  const auto install = [&] { return wait(u, [&] { u.install(*found.found, app); }); };
  const auto untouched = [&] { return contents(app) == "old" && !QFile::exists(app + ".part"); };
  CHECK(!install().installed && untouched());  // no such file
  server.pages["/file"] = QByteArray(3 << 20, 'x');
  CHECK(!install().installed && untouched());  // another file of that size
  server.pages["/file"] = file + "more";
  CHECK(!install().installed && untouched());
  server.pages["/file"] = file.first(1000);
  CHECK(!install().installed && untouched());
  server.pages["/file"] = file;
  CHECK(install().installed);
  CHECK(contents(app) == file && contents(app + ".old") == "old" && !QFile::exists(app + ".part"));
  CHECK(QFile::permissions(app) & QFile::ExeOwner);
  CHECK(roll_back(app) && contents(app) == "old");
  CHECK(!roll_back(app) && contents(app) == "old");
}

// A made-up installation, with files beside it that are not Russet's
Settings pretend(const QString& folder) {
  Settings s;
  s.data_folder = folder;
  const QString id = QString::fromStdString(supported_firmware().id());
  write(s.systems() + "/" + id + "/.russet", "");
  write(s.systems() + "/" + id + "/.ready", "");
  write(s.systems() + "/" + id + "/root/bin/ls", "x");
  write(s.machine() + "/.russet", "");
  write(s.machine() + "/upper/mine", "x");
  write(s.cache() + "/.russet", "");
  write(s.cache() + "/code", "x");
  write(folder + "/notes.txt", "mine");
  s.save();
  return s;
}

void test_removing(const QString& folder) {
  Settings s = pretend(folder + "/data");
  CHECK(mac_installed(s));
  CHECK(remove_mac(s, false).isEmpty());
  CHECK(!mac_installed(s) && contents(s.machine() + "/upper/mine") == "x");
  s = pretend(folder + "/data");
  CHECK(remove_everything(s).isEmpty());
  CHECK(QDir(folder + "/data").entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot) == QStringList{"notes.txt"});
  CHECK(!QFile::exists(Settings::file()));
  // Folders of the same names that Russet did not make
  s = pretend(folder + "/other");
  QFile::remove(s.cache() + "/.russet");
  CHECK(remove_everything(s).contains("not Russet's"));
  CHECK(contents(s.cache() + "/code") == "x");
}

void test_window(const QString& folder) {
  Settings s = pretend(folder + "/window");
  Server server;
  qputenv("RUSSET_UPDATE_URL", server.at("/latest").toLatin1());
  qputenv("APPIMAGE", (folder + "/None.AppImage").toLocal8Bit());
  Launcher w;
  w.memory = [] { return 16000; };
  w.show();
  const auto b = [&](const char* name) { return w.findChild<QPushButton*>(name); };
  CHECK(b("launch")->isVisible() && b("launch")->text() == "Launch macOS");
  CHECK(app_icon().availableSizes().size() == 7 && !w.findChild<QLabel*>("name")->pixmap().isNull());
  picture(w, "home");
  b("updates")->click();
  picture(w, "updates");
  CHECK(b("update-check")->isVisible() && !b("update-install")->isVisible());
  QCoreApplication::processEvents();
  CHECK(server.asked == 0);  // not before it is told to
  w.findChild<QPushButton*>("settings")->click();
  auto* key = w.findChild<QLineEdit*>("release-key");
  CHECK(key->isVisible());
  picture(w, "settings");
  key->setText("Ctrl + Shift + F5");
  b("save")->click();
  CHECK(Settings::load().release_key == "Ctrl+Shift+F5");

  // Launching, with a program that ends as if macOS had shut down
  write(folder + "/session", "#!/bin/sh\necho \"$@\" > " + folder.toUtf8() + "/arguments\n");
  QFile::setPermissions(folder + "/session", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  qputenv("RUSSET_SESSION", (folder + "/session").toLocal8Bit());
  b("launch")->click();
  QEventLoop loop;
  QTimer t;
  int turns = 0;
  QObject::connect(&t, &QTimer::timeout, [&] {
    if ((QFile::exists(folder + "/arguments") && b("launch")->isEnabled()) || ++turns > 100) loop.quit();
  });
  t.start(50);
  loop.exec();
  CHECK(w.isVisible());  // back after macOS
  CHECK(contents(folder + "/arguments").contains("--release-key --window-option Ctrl+Shift+F5"));

  CHECK(panel_for({1920, 1080}, 1) == "1920x1080@120");
  CHECK(panel_for({3840, 2160}, 2) == "3840x2160@220");
  CHECK(panel_for({5120, 1440}, 1) == "4096x1152@120");
  CHECK(panel_for({2559, 1439}, 1.25) == "2558x1438@120");
  CHECK(panel_for({0, 0}, 1).isEmpty());
  {
    // The drive macOS is on is not connected
    Settings away = Settings::load();
    away.data_folder = away.installed_in = "/no/such/drive/russet";
    away.save();
    Launcher l;
    l.memory = [] { return 16000; };
    l.show();
    CHECK(l.findChild<QPushButton*>("launch")->text() == "Look again");
    s.save();
  }

  CHECK(remove_mac(s, false).isEmpty());
  Launcher fresh;
  fresh.memory = [] { return 16000; };
  fresh.show();
  CHECK(fresh.findChild<QPushButton*>("launch")->text() == "Install macOS...");
  fresh.findChild<QPushButton*>("launch")->click();
  auto* data = fresh.findChild<QLineEdit*>("data-folder");
  CHECK(data->isVisible());
  data->setText("relative");
  CHECK(!fresh.findChild<QPushButton*>("install")->isEnabled());
  data->setText("/proc/russet");
  CHECK(!fresh.findChild<QPushButton*>("install")->isEnabled());
  data->setText(folder + "/a,b");
  CHECK(!fresh.findChild<QPushButton*>("install")->isEnabled());
  data->setText(folder + "/good");
  CHECK(fresh.findChild<QLineEdit*>("firmware-folder")->text() == folder + "/good/firmware");
  CHECK(fresh.findChild<QLabel*>("space")->text().contains("needed"));
  picture(fresh, "install");
}

}  // namespace

int main(int argc, char** argv) {
  QTemporaryDir folder;
  qputenv("XDG_CONFIG_HOME", (folder.path() + "/config").toLocal8Bit());
  qputenv("XDG_DATA_HOME", (folder.path() + "/share").toLocal8Bit());
  qunsetenv("RUSSET_UPDATE_URL");
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  test_settings();
  test_updates(folder.path());
  test_removing(folder.path());
  test_window(folder.path());
  return check::result();
}
