// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdexcept>
#include <string>

namespace russet {

// A failure whose text is written for the user
struct InstallError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// The user cancelled. Whatever was downloaded stays, for the next try.
struct Cancelled : InstallError {
  Cancelled() : InstallError("cancelled") {}
};

}  // namespace russet
