// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher/window.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QSvgRenderer>
#include <QVBoxLayout>

#include "install/error.hpp"
#include "install/files.hpp"
#include "launcher/appmenu.hpp"
#include "launcher/drive.hpp"
#include "launcher/report.hpp"
#include "version.h"

namespace russet {
namespace {

QString gb(quint64 bytes) { return QString::number(static_cast<double>(bytes) / 1e9, 'f', 1) + " GB"; }

QLabel* words(const QString& text = "") {
  auto* l = new QLabel(text);
  l->setWordWrap(true);
  l->setTextInteractionFlags(Qt::TextSelectableByMouse);
  return l;
}

QPushButton* button(const QString& text, const QObject* on, auto what) {
  auto* b = new QPushButton(text);
  QObject::connect(b, &QPushButton::clicked, on, what);
  return b;
}

// Whether any part of the path is hidden, which keeps desktop search out
bool hidden(const QString& path) {
  for (const QString& p : path.split('/'))
    if (p.startsWith('.')) return true;
  return false;
}

std::filesystem::path path(const QString& s) { return QFile::encodeName(s).toStdString(); }

QString text_of(const Version& v) { return QString("%1.%2.%3").arg(v.major).arg(v.minor).arg(v.patch); }

constexpr const char* kMark = ":/packaging/io.github.audixdev.Russet.svg";

// Drawn here, as QIcon and QPixmap read SVG files only where Qt finds its plugins for them
QPixmap drawing(const QString& file, QSize size, qreal ratio) {
  QPixmap p(size * ratio);
  p.fill(Qt::transparent);
  QSvgRenderer svg(file);
  if (!svg.isValid()) return {};
  svg.setAspectRatioMode(Qt::KeepAspectRatio);
  QPainter painter(&p);
  svg.render(&painter);
  painter.end();
  p.setDevicePixelRatio(ratio);
  return p;
}

}  // namespace

QIcon app_icon() {
  QIcon icon;
  for (const int size : {16, 24, 32, 48, 64, 128, 256}) icon.addPixmap(drawing(kMark, QSize(size, size), 1.0));
  return icon;
}

Launcher::Launcher() {
  setWindowTitle("Russet");
  resize(620, 520);
  pages_ = new QStackedWidget;
  setCentralWidget(pages_);
  pages_->addWidget(home_ = home_page());
  pages_->addWidget(install_page_ = install_page());
  pages_->addWidget(updates_ = updates_page());
  pages_->addWidget(settings_page_ = settings_page());

  connect(&mac_, &Mac::started, this, &QWidget::hide);
  connect(&mac_, &Mac::ended, this, &Launcher::mac_ended);
  connect(&install_, &InstallJob::progress, this, &Launcher::install_progress);
  connect(&install_, &InstallJob::done, this, &Launcher::install_done);
  show_home();
  if (settings_.check_updates && !appimage_.isEmpty()) start_check();
}

QVBoxLayout* Launcher::page(QWidget* w, const QString& title) {
  auto* all = new QVBoxLayout(w);
  all->setContentsMargins(28, 20, 28, 20);
  auto* top = new QHBoxLayout;
  auto* back = button("Back", this, [this] { show_home(); });
  back->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));
  back->setObjectName("back");
  auto* name = new QLabel(title);
  QFont f = name->font();
  f.setPointSizeF(f.pointSizeF() * 1.5);
  name->setFont(f);
  top->addWidget(name, 1);
  top->addWidget(back);
  all->addLayout(top);
  all->addSpacing(12);
  auto* content = new QVBoxLayout;
  content->setSpacing(10);
  all->addLayout(content, 1);
  return content;
}

// ---- The menu

QWidget* Launcher::home_page() {
  auto* w = new QWidget;
  auto* all = new QVBoxLayout(w);
  all->setContentsMargins(28, 28, 28, 28);
  auto* brand = new QHBoxLayout;
  brand->setSpacing(18);
  auto* mark = new QLabel;
  mark->setPixmap(drawing(kMark, QSize(96, 96), devicePixelRatioF()));
  brand->addWidget(mark);
  brand->addWidget(name_ = new QLabel);
  brand->addStretch(1);
  name_->setObjectName("name");
  name_->setAccessibleName("Russet");
  show_name();
  all->addLayout(brand);
  all->addSpacing(8);
  all->addWidget(mac_version_ = words());
  all->addWidget(words("Russet " RUSSET_VERSION));
  all->addStretch(1);
  all->addWidget(home_note_ = words());
  launch_ = button("", this, [this] {
    if (launch_->text() == "Look again") show_home();
    else if (mac_installed(settings_)) launch();
    else show_install();
  });
  launch_->setObjectName("launch");
  launch_->setMinimumHeight(56);
  QFont f = launch_->font();
  f.setPointSizeF(f.pointSizeF() * 1.3);
  launch_->setFont(f);
  all->addWidget(launch_);
  auto* row = new QHBoxLayout;
  updates_button_ = button("Updates", this, [this] { show_updates(); });
  updates_button_->setObjectName("updates");
  auto* settings = button("Settings", this, [this] { show_settings(); });
  settings->setObjectName("settings");
  menu_add_ = button("Add to app menu", this, [this] { change_app_menu(true); });
  menu_add_->setObjectName("app-menu");
  for (auto* b : {updates_button_, settings, menu_add_}) {
    b->setMinimumHeight(40);
    row->addWidget(b);
  }
  all->addLayout(row);
  return w;
}

void Launcher::show_name() {
  const bool dark = palette().color(QPalette::Window).lightness() < 128;
  const char* letters = dark ? ":/branding/wordmark-light.svg" : ":/branding/wordmark-dark.svg";
  name_->setPixmap(drawing(letters, QSize(192, 48), devicePixelRatioF()));
}

void Launcher::changeEvent(QEvent* e) {
  QMainWindow::changeEvent(e);
  if (name_ && e->type() == QEvent::PaletteChange) show_name();
}

void Launcher::show_home() {
  const Firmware& f = supported_firmware();
  const bool there = mac_installed(settings_);
  // Installed once, and now the whole folder is gone
  const bool away = !there && QFile::exists(Settings::file()) && !settings_.installed_in.isEmpty() && !QFile::exists(settings_.installed_in);
  const QString mac = QString("macOS %1 (%2)").arg(QString::fromStdString(f.version), QString::fromStdString(f.build));
  mac_version_->setText(there ? mac : away ? "macOS is not here now" : "macOS is not installed");
  launch_->setText(there ? "Launch macOS" : away ? "Look again" : "Install macOS...");
  launch_->setDefault(true);
  const QString slow = there ? slow_drive(settings_.data_folder) : "";
  updates_button_->setText(release_ ? "Update to " + text_of(release_->version) + "..." : "Updates");
  refresh_app_menu();
  home_note_->setText(there ? (slow.isEmpty() ? "" : slow + "\n\n") + settings_.release_key + " gives your keyboard and mouse back while macOS runs."
                    : away ? settings_.installed_in + " is not there. If it is on an external drive, connect the drive and open this again."
                           : "");
  pages_->setCurrentWidget(home_);
}

void Launcher::launch() {
  constexpr int kComfortable = 7000;  // the desktop with a browser and a few programs
  if (const int free = memory(); free > 0 && free < kComfortable) {
    QMessageBox ask(QMessageBox::Question, "Russet", QString("Only %1 GB of memory are free. macOS wants some 7 to 8 GB.").arg(free / 1000.0, 0, 'f', 1),
                    QMessageBox::Cancel, this);
    ask.setInformativeText("Your computer may become very slow. Closing big programs first, such as a browser, helps.");
    auto* anyway = ask.addButton("Launch anyway", QMessageBox::AcceptRole);
    ask.exec();
    if (ask.clickedButton() != anyway) return;
  }
  home_note_->setText("Starting...");
  launch_->setEnabled(false);
  mac_.start(settings_, panel_for((QSizeF(screen()->size()) * screen()->devicePixelRatio()).toSize(), screen()->devicePixelRatio()));
}

void Launcher::mac_ended(const QString& problem) {
  launch_->setEnabled(true);
  if (closing_) {
    close();
    return;
  }
  show_home();
  show();
  if (problem.isEmpty()) return;
  const std::unique_ptr<QDialog> d(problem_window(this, settings_, problem));
  d->exec();
}

void Launcher::closeEvent(QCloseEvent* e) {
  if (install_.running()) {
    if (QMessageBox::question(this, "Russet", "Stop installing macOS? What was downloaded is kept.") == QMessageBox::Yes) {
      closing_ = true;
      install_.cancel();
    }
    e->ignore();
    return;
  }
  if (mac_.running()) {
    closing_ = true;
    mac_.stop();
    e->ignore();
    return;
  }
  e->accept();
  QCoreApplication::quit();  // hidden while macOS ran, it may not count as the last window
}

// ---- Installing

QWidget* Launcher::install_page() {
  auto* w = new QWidget;
  auto* all = page(w, "Install macOS");
  const Firmware& f = supported_firmware();
  all->addWidget(words(QString("This installs macOS %1 (%2) from Apple's own files. It takes a few minutes once they are there.")
                           .arg(QString::fromStdString(f.version), QString::fromStdString(f.build))));
  install_choices_ = new QWidget;
  auto* form = new QFormLayout(install_choices_);
  form->setContentsMargins(0, 0, 0, 0);
  const auto chooser = [this](QLineEdit*& edit, const QString& title, bool file) {
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(edit = new QLineEdit, 1);
    QLineEdit* e = edit;
    row->addWidget(button("Choose...", this, [this, e, title, file] {
      const QString p = file ? QFileDialog::getOpenFileName(this, title, QFileInfo(e->text()).path(), "IPSW (*.ipsw)")
                             : QFileDialog::getExistingDirectory(this, title, e->text());
      if (!p.isEmpty()) e->setText(p);
    }));
    connect(e, &QLineEdit::textChanged, this, [this] { refresh_space(); });
    return box;
  };
  auto* data = chooser(data_folder_, "Where macOS goes", false);
  data_folder_->setObjectName("data-folder");
  form->addRow("macOS and its data", data);
  form->addRow("Apple's files", download_ = new QRadioButton(QString("Download them from Apple (%1, less what is already there)").arg(gb(f.download_size()))));
  auto* firmware = chooser(firmware_folder_, "Where the download goes", false);
  firmware_folder_->setObjectName("firmware-folder");
  form->addRow("Download to", firmware);
  form->addRow("", keep_ = new QCheckBox("Keep the download after installing"));
  form->addRow("", local_ = new QRadioButton("Use an IPSW I have"));
  auto* ipsw = chooser(ipsw_, "Choose the IPSW", true);
  ipsw_->setObjectName("ipsw");
  form->addRow("IPSW", ipsw);
  download_->setChecked(true);
  // The download goes into the same folder until the user picks another for it.
  connect(data_folder_, &QLineEdit::textChanged, this, [this, before = QString()](const QString& now) mutable {
    if (firmware_folder_->text() == before + "/firmware") firmware_folder_->setText(now + "/firmware");
    before = now;
  });
  connect(download_, &QRadioButton::toggled, this, [this] { refresh_space(); });
  all->addWidget(install_choices_);
  all->addWidget(space_ = words());
  space_->setObjectName("space");
  all->addStretch(1);
  all->addWidget(install_status_ = words());
  install_status_->setObjectName("install-status");
  all->addWidget(install_bar_ = new QProgressBar);
  auto* row = new QHBoxLayout;
  row->addStretch(1);
  row->addWidget(install_cancel_ = button("Cancel", this, [this] {
    install_cancel_->setEnabled(false);
    install_.cancel();
  }));
  row->addWidget(install_button_ = button("Install", this, [this] { begin_install(); }));
  install_button_->setObjectName("install");
  all->addLayout(row);
  return w;
}

void Launcher::show_install() {
  if (!install_.running()) {
    data_folder_->setText(settings_.data_folder);
    firmware_folder_->setText(settings_.firmware());
    install_bar_->hide();
    install_cancel_->hide();
    install_status_->clear();
  }
  refresh_space();
  pages_->setCurrentWidget(install_page_);
}

InstallOptions Launcher::install_options() const {
  Settings s = settings_;
  s.data_folder = QDir::cleanPath(data_folder_->text().trimmed());
  InstallOptions o;
  o.system_folder = path(s.systems());
  o.firmware_folder = path(QDir::cleanPath(firmware_folder_->text().trimmed()));
  if (local_->isChecked()) o.ipsw = path(ipsw_->text().trimmed());
  o.keep_download = keep_->isChecked();
  o.fwprep = path(part("RUSSET_FWPREP", "../libexec/russet/fwprep"));
  return o;
}

void Launcher::refresh_space() {
  if (!install_button_ || install_.running()) return;
  const bool local = local_->isChecked();
  firmware_folder_->setEnabled(!local);
  keep_->setEnabled(!local);
  ipsw_->setEnabled(local);
  const QString data = data_folder_->text().trimmed(), firmware = firmware_folder_->text().trimmed();
  bool ok = QDir::isAbsolutePath(data) && (local ? QFileInfo(ipsw_->text().trimmed()).isFile() : QDir::isAbsolutePath(firmware));
  QStringList lines;
  if (!ok) {
    lines << (local ? "Choose a folder and an IPSW file." : "Choose both folders.");
  } else if (data.contains(',') || data.contains(':')) {
    ok = false;
    lines << "The folder for macOS may have no comma or colon in its name.";
  } else {
    try {
      const InstallOptions o = install_options();
      for (const auto& folder : {o.system_folder, local ? o.system_folder : o.firmware_folder})
        if (const std::string why = folder_problem(folder); !why.empty()) throw InstallError(why);
      for (const auto& need : Installer(supported_firmware(), install_options()).space_needed()) {
        lines << QString("%1: %2 needed, %3 free%4").arg(QString::fromStdString(need.folder.string()), gb(need.needed), gb(need.free), need.enough() ? "" : ". That is not enough.");
        ok = ok && need.enough();
      }
    } catch (const std::exception& e) {
      ok = false;
      lines << QString::fromUtf8(e.what());
    }
    if (const QString slow = slow_drive(data); !slow.isEmpty()) lines << slow;
    if (!hidden(data)) lines << "Your desktop's file search may index macOS's many files there, which slows the computer down. It leaves folders alone whose names start with a dot.";
  }
  space_->setText(lines.join('\n'));
  install_button_->setEnabled(ok);
}

void Launcher::begin_install() {
  settings_.data_folder = QDir::cleanPath(data_folder_->text().trimmed());
  const QString firmware = QDir::cleanPath(firmware_folder_->text().trimmed());
  settings_.firmware_folder.clear();
  if (firmware != settings_.firmware()) settings_.firmware_folder = firmware;
  settings_.save();
  install_choices_->setEnabled(false);
  install_button_->setEnabled(false);
  install_cancel_->setEnabled(true);
  install_cancel_->show();
  install_bar_->setRange(0, 0);
  install_bar_->show();
  install_.start(install_options());
}

void Launcher::install_progress(int step, qulonglong done, qulonglong total) {
  static constexpr const char* names[] = {"Checking", "Downloading from Apple", "Verifying", "Unpacking", "Finishing"};
  install_status_->setText(names[step] + (total ? QString(": %1 of %2").arg(gb(done), gb(total)) : QString("...")));
  install_bar_->setRange(0, total ? 1000 : 0);
  if (total) install_bar_->setValue(static_cast<int>(static_cast<double>(done) / static_cast<double>(total) * 1000));
}

void Launcher::install_done(const QString& problem, bool cancelled) {
  install_choices_->setEnabled(true);
  install_bar_->hide();
  install_cancel_->hide();
  if (closing_) {
    close();
    return;
  }
  refresh_space();
  if (cancelled) install_status_->setText("Cancelled. What was downloaded is kept, for the next try.");
  else if (!problem.isEmpty()) install_status_->setText(problem);
  else {
    settings_.installed_in = settings_.data_folder;
    settings_.save();
    show_home();
  }
}

// ---- Updates

QWidget* Launcher::updates_page() {
  auto* w = new QWidget;
  auto* all = page(w, "Updates");
  all->addWidget(words("This is Russet " RUSSET_VERSION ". Updating it does not touch macOS or your files in it."));
  all->addWidget(update_status_ = words());
  update_status_->setObjectName("update-status");
  update_notes_ = words();
  update_notes_->setTextFormat(Qt::PlainText);
  update_notes_->setAlignment(Qt::AlignTop);
  auto* scroll = new QScrollArea;
  scroll->setWidget(update_notes_);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  all->addWidget(scroll, 1);
  all->addWidget(update_bar_ = new QProgressBar);
  all->addWidget(update_always_ = new QCheckBox("Look for a new version when Russet opens"));
  update_always_->setObjectName("update-always");
  update_always_->setToolTip("Asks GitHub. Nothing is downloaded or installed before you say so.");
  connect(update_always_, &QCheckBox::clicked, this, [this](bool on) {
    settings_.check_updates = on;
    settings_.save();
  });
  auto* row = new QHBoxLayout;
  row->addWidget(update_back_ = button("Go back to the version before", this, [this] {
    if (QMessageBox::question(this, "Russet", "Put the version before this one back?") != QMessageBox::Yes) return;
    update_status_->setText(roll_back(appimage_) ? "Done. Close Russet and open it again to use it." : "That version could not be put back.");
    update_back_->setVisible(QFile::exists(appimage_ + ".old"));
  }));
  row->addStretch(1);
  row->addWidget(update_cancel_ = button("Cancel", this, [this] { updater_.cancel(); }));
  row->addWidget(update_install_ = button("Update", this, [this] {
    if (!release_) return;
    if (QMessageBox::question(this, "Russet", QString("Download Russet %1 (%2) and put it in place of this version?").arg(text_of(release_->version), gb(static_cast<quint64>(release_->size)))) != QMessageBox::Yes)
      return;
    updating_ = true;
    update_install_->hide();
    update_check_->setEnabled(false);
    update_bar_->setRange(0, 0);
    update_bar_->show();
    update_cancel_->show();
    updater_.install(*release_, appimage_);
  }));
  row->addWidget(update_check_ = button("Check for updates", this, [this] {
    start_check();
  }));
  update_install_->setObjectName("update-install");
  update_check_->setObjectName("update-check");
  all->addLayout(row);

  const auto settled = [this](const QString& text) {
    checking_ = updating_ = false;
    update_status_->setText(text);
    update_check_->setEnabled(true);
    update_bar_->hide();
    update_cancel_->hide();
    update_back_->setVisible(!appimage_.isEmpty() && QFile::exists(appimage_ + ".old"));
  };
  connect(&updater_, &Updater::found, this, [this, settled](const Release& r) {
    release_ = r;
    settled("");
    show_release();
    updates_button_->setText("Update to " + text_of(r.version) + "...");
  });
  connect(&updater_, &Updater::up_to_date, this, [settled] { settled("This is the latest version."); });
  connect(&updater_, &Updater::failed, this, settled);
  connect(&updater_, &Updater::progress, this, [this](qint64 done, qint64 total) {
    update_bar_->setRange(0, 1000);
    update_bar_->setValue(static_cast<int>(static_cast<double>(done) / static_cast<double>(total) * 1000));
  });
  connect(&updater_, &Updater::installed, this, [this, settled] {
    release_.reset();
    update_notes_->clear();
    updates_button_->setText("Updates");
    settled("Updated. Close Russet and open it again to use the new version. The one before is kept beside it.");
  });
  if (const QString at = qEnvironmentVariable("RUSSET_UPDATE_URL"); !at.isEmpty()) updater_.address = QUrl(at);
  return w;
}

void Launcher::start_check() {
  release_.reset();
  update_notes_->clear();
  update_install_->hide();
  checking_ = true;
  update_status_->setText("Asking GitHub...");
  update_check_->setEnabled(false);
  updater_.check();
}

void Launcher::show_release() {
  update_status_->setText("Russet " + text_of(release_->version) + " is there.");
  update_notes_->setText(release_->notes);
  update_install_->show();
}

void Launcher::show_updates() {
  if (updating_) return pages_->setCurrentWidget(updates_);
  const Installed how = installed_as(QCoreApplication::applicationFilePath(), appimage_);
  update_bar_->hide();
  update_cancel_->hide();
  update_install_->hide();
  update_notes_->clear();
  update_check_->setVisible(how == Installed::kAppImage);
  update_back_->setVisible(how == Installed::kAppImage && QFile::exists(appimage_ + ".old"));
  update_always_->setVisible(how == Installed::kAppImage);
  update_always_->setChecked(settings_.check_updates);
  if (how == Installed::kAppImage) {
    if (checking_) update_status_->setText("Asking GitHub...");
    else if (release_) show_release();
    else update_status_->setText("Nothing is downloaded or installed before you say so.");
  } else if (how == Installed::kNix) {
    update_status_->setText("Nix installed this Russet, and Nix updates it. In the folder of your flake:");
    update_notes_->setText(
        "nix flake update russet\n\n"
        "and then, for a NixOS configuration:\n\n"
        "sudo nixos-rebuild switch --flake .\n\n"
        "or, installed with nix profile, only this:\n\n"
        "nix profile upgrade russet");
  } else {
    update_status_->setText("This Russet was built from its source. Update it the same way.");
  }
  pages_->setCurrentWidget(updates_);
}

// ---- Settings

QWidget* Launcher::settings_page() {
  auto* w = new QWidget;
  auto* all = page(w, "Settings");
  auto* form = new QFormLayout;
  form->addRow("Give keyboard and mouse back", release_key_ = new QLineEdit);
  release_key_->setObjectName("release-key");
  release_key_->setToolTip("Ctrl, Shift, Alt or Meta with a letter, digit or F key, such as Ctrl+Alt+G");
  form->addRow("", swap_ = new QCheckBox("Alt is Command and Meta is Option (otherwise Meta is Command)"));
  form->addRow("", sound_ = new QCheckBox("Play macOS's sound"));
  form->addRow("Graphics card", gpu_ = new QComboBox);
  gpu_->addItem("Automatic", "");
  for (const Gpu& g : find_gpus()) gpu_->addItem(g.name, g.id);
  form->addRow("Memory for macOS", memory_ = new QSpinBox);
  memory_->setRange(0, 1024);
  memory_->setSuffix(" GB");
  memory_->setSpecialValueText("Automatic");
  form->addRow("Folders", folders_ = words());
  if (!appimage_.isEmpty()) {
    form->addRow("App menu", menu_change_ = button("", this, [this] { change_app_menu(!in_app_menu(appimage_)); }));
    menu_change_->setObjectName("app-menu-change");
  }
  all->addLayout(form);
  all->addStretch(1);
  auto* row = new QHBoxLayout;
  auto* remove = button("Remove macOS...", this, [this] { this->remove(); });
  remove->setObjectName("remove");
  row->addWidget(remove);
  row->addStretch(1);
  auto* save = button("Save", this, [this] { save_settings(); });
  save->setObjectName("save");
  row->addWidget(save);
  all->addLayout(row);
  return w;
}

void Launcher::refresh_app_menu() {
  const bool there = appimage_.isEmpty() || in_app_menu(appimage_);
  menu_add_->setVisible(!there);
  if (menu_change_) menu_change_->setText(there ? "Remove Russet from it" : "Add Russet to it");
}

void Launcher::change_app_menu(bool add) {
  const QString problem = add ? add_to_app_menu(appimage_) : remove_from_app_menu();
  refresh_app_menu();
  if (!problem.isEmpty()) QMessageBox::warning(this, "Russet", problem);
  else if (add) QMessageBox::information(this, "Russet", "Russet is among your apps now. If you move its AppImage, add it again.");
}

void Launcher::show_settings() {
  release_key_->setText(settings_.release_key);
  swap_->setChecked(settings_.swap_command_option);
  sound_->setChecked(settings_.sound);
  gpu_->setCurrentIndex(std::max(0, gpu_->findData(settings_.gpu)));
  memory_->setValue(settings_.memory / 1024);
  folders_->setText("macOS and its data: " + settings_.data_folder + "\nApple's files: " + settings_.firmware() +
                    "\nThese settings: " + Settings::file());
  pages_->setCurrentWidget(settings_page_);
}

void Launcher::save_settings() {
  const QString key = release_key_->text().remove(' ');
  if (!is_release_key(key)) {
    QMessageBox::warning(this, "Russet", "\"" + key + "\" cannot be used. Write Ctrl, Shift, Alt or Meta with one more key, such as Ctrl+Alt+G.");
    return;
  }
  settings_.release_key = key;
  settings_.swap_command_option = swap_->isChecked();
  settings_.sound = sound_->isChecked();
  settings_.gpu = gpu_->currentData().toString();
  settings_.memory = memory_->value() * 1024;
  settings_.save();
  show_home();
}

void Launcher::remove() {
  QMessageBox ask(QMessageBox::Warning, "Russet", "What should be removed? This cannot be undone.", QMessageBox::Cancel, this);
  ask.setInformativeText("macOS only: your files and apps in macOS stay, for when you install it again.\n"
                         "Everything: macOS, all your files and apps in it, and Russet's settings.");
  auto* system = ask.addButton("macOS only", QMessageBox::DestructiveRole);
  auto* everything = ask.addButton("Everything", QMessageBox::DestructiveRole);
  ask.setDefaultButton(QMessageBox::Cancel);
  ask.exec();
  if (ask.clickedButton() != system && ask.clickedButton() != everything) return;
  const bool all = ask.clickedButton() == everything;
  if (all && QMessageBox::warning(this, "Russet", "All files in your macOS will be gone for good. Remove everything?",
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
    return;
  setEnabled(false);
  QCoreApplication::processEvents();
  const QString problem = all ? remove_everything(settings_) : remove_mac(settings_, false);
  setEnabled(true);
  if (!problem.isEmpty()) QMessageBox::warning(this, "Russet", problem);
  else if (!all) {
    settings_.installed_in.clear();
    settings_.save();
  }
  if (all && problem.isEmpty()) settings_ = Settings::load();
  show_home();
}

}  // namespace russet
