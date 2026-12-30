// SPDX-License-Identifier: GPL-3.0-or-later
// For iDroid's host tests, each linked with a few of the kernel's files: what those files call only on a host that
// translates guest code (x86Sim's debugger stub) or in parts the test does not reach. Weak, so the real ones win.
#include <atomic>
#include <cstdint>

#define WEAK __attribute__((weak))
namespace idroid {
namespace gdbstub {
WEAK std::atomic<int> g_req{0};
WEAK void check_request() {}
WEAK void exiting_status(int) {}
WEAK void exiting_signal(int) {}
}  // namespace gdbstub
namespace hostlink { WEAK bool watched() { return false; } }
namespace iosurface { WEAK void drawn(uint32_t) {} }
namespace proc {
WEAK int32_t host_pid_of(int32_t) { return -1; }
WEAK bool shown_as_debugged(int32_t) { return false; }
}  // namespace proc
}  // namespace idroid
