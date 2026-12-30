// SPDX-License-Identifier: GPL-3.0-or-later
// The least a test needs: CHECK counts failures, and main returns check::result().
#pragma once
#include <cstdio>

namespace check {
inline int failures = 0;
inline int result() { return failures == 0 ? 0 : 1; }
}  // namespace check

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
      ++check::failures;                                                        \
    }                                                                           \
  } while (0)
