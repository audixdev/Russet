# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(russet-panel main.cpp)
target_link_libraries(russet-panel PRIVATE russet-panel-link SDL3::SDL3)
target_compile_options(russet-panel PRIVATE -Wall -Wextra)
