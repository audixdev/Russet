// SPDX-License-Identifier: GPL-3.0-or-later
// What the user sees, and can pass on, when macOS did not run as it should.
#pragma once

#include <QString>

#include "launcher/settings.hpp"

class QDialog;
class QWidget;

namespace russet {

QString logs_folder(const Settings& s);

// The problem, the computer and the ends of the logs, as text for a bug report. The home folder's name is left out.
QString problem_report(const Settings& s, const QString& problem);

// Says the problem, with buttons for the logs and the report
QDialog* problem_window(QWidget* parent, const Settings& s, const QString& problem);

}  // namespace russet
