// SPDX-License-Identifier: GPL-3.0-or-later
// russet: the launcher.
#include <QApplication>

#include "launcher/window.hpp"
#include "version.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setApplicationName("russet");
  app.setApplicationDisplayName("Russet");
  app.setApplicationVersion(RUSSET_VERSION);
  app.setDesktopFileName("io.github.audixdev.Russet");
  app.setQuitOnLastWindowClosed(false);  // the window hides while macOS runs
  russet::Launcher window;
  window.show();
  return app.exec();
}
