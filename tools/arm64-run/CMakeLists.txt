# SPDX-License-Identifier: GPL-3.0-or-later
# A test tool: runs static arm64 Linux programs, to try the translator without anything of macOS's.
add_executable(arm64-run main.cpp)
target_link_libraries(arm64-run PRIVATE dynarmic)
target_compile_options(arm64-run PRIVATE -Wall -Wextra -mcx16)
