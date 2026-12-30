// SPDX-License-Identifier: GPL-3.0-or-later
// Where macOS's processes run: namespaces of their own, made without root. Nothing here changes the host, and the
// kernel undoes all of it when the last process inside ends.
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace russet {

// A machine's folders. The installed system stays as it is; all that macOS writes goes to `upper`.
struct MachinePaths {
  std::filesystem::path system;   // the prepared system (…/macOS-…/root), shared by machines
  std::filesystem::path machine;  // this machine's folder
  std::filesystem::path upper() const { return machine / "changes"; }
  std::filesystem::path work() const { return machine / "work"; }
  std::filesystem::path root() const { return machine / "root"; }  // macOS's /, seen inside only
};

// Puts this process, which must have one thread, into a user and a mount namespace of its own, and mounts the machine
// at root(). Throws std::runtime_error.
void enter_machine(const MachinePaths& paths);

struct Output {
  int in, out, err;  // the program's standard descriptors
};

// Starts a program in a new PID namespace, whose end ends every process inside. Ends with this process, however that
// ends. Returns the pid of a process that waits for it and ends with its exit code, or 128 + the signal that ended it.
// `first`: as process 1, as launchd needs to be. Linux keeps signals from process 1, so any other program is started
// as a child of one that only waits for it.
pid_t start_in_namespace(const std::vector<std::string>& args, const std::filesystem::path& folder, Output io, bool first);

}  // namespace russet
