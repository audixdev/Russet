// SPDX-License-Identifier: GPL-3.0-or-later
// Russet's own window: a menu, and a page for each thing in it.
#pragma once

#include <functional>

#include <QIcon>
#include <QMainWindow>
#include <optional>

#include "launcher/mac.hpp"
#include "launcher/settings.hpp"
#include "launcher/updates.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace russet {

// Russet's own, in the sizes desktops ask for
QIcon app_icon();

class Launcher : public QMainWindow {
  Q_OBJECT
 public:
  std::function<int()> memory = free_memory;  // a test's own
  Launcher();

 protected:
  void closeEvent(QCloseEvent* e) override;
  void changeEvent(QEvent* e) override;

 private:
  QWidget* home_page();
  void show_name();  // in the letters for a light or a dark desktop
  QWidget* install_page();
  QWidget* updates_page();
  QWidget* settings_page();
  // A page with a title and a way back to the menu; its content goes into the layout returned.
  QVBoxLayout* page(QWidget* w, const QString& title);

  void show_home();
  void show_install();
  void show_updates();
  void show_settings();
  void launch();
  void mac_ended(const QString& problem);

  void refresh_space();
  void begin_install();
  void install_progress(int step, qulonglong done, qulonglong total);
  void install_done(const QString& problem, bool cancelled);
  InstallOptions install_options() const;

  void start_check();
  void show_release();
  void refresh_app_menu();
  void change_app_menu(bool add);

  void remove();
  void save_settings();

  Settings settings_ = Settings::load();
  Mac mac_;
  InstallJob install_;
  Updater updater_;
  std::optional<Release> release_;
  const QString appimage_ = qEnvironmentVariable("APPIMAGE");
  bool closing_ = false, checking_ = false, updating_ = false;

  QStackedWidget* pages_;
  QWidget *home_, *install_page_, *updates_, *settings_page_;
  // The menu
  QPushButton *launch_, *updates_button_, *menu_add_;
  QLabel *mac_version_, *home_note_, *name_ = nullptr;
  // Installing
  QLineEdit *data_folder_, *firmware_folder_, *ipsw_;
  QRadioButton *download_, *local_;
  QCheckBox* keep_;
  QLabel *space_, *install_status_;
  QProgressBar* install_bar_;
  QPushButton *install_button_, *install_cancel_;
  QWidget* install_choices_;
  // Updates
  QLabel* update_status_;
  QLabel* update_notes_;
  QProgressBar* update_bar_;
  QCheckBox* update_always_;
  QPushButton *update_check_, *update_install_, *update_cancel_, *update_back_;
  // Settings
  QLineEdit* release_key_;
  QCheckBox *swap_, *sound_;
  QComboBox* gpu_;
  QSpinBox* memory_;
  QLabel* folders_;
  QPushButton* menu_change_ = nullptr;
};

}  // namespace russet
