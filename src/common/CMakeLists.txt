# SPDX-License-Identifier: GPL-3.0-or-later
# What every Russet program shares.
configure_file(version.h.in version.h @ONLY)
add_library(russet-common STATIC version.cpp)
target_include_directories(russet-common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(russet-common PRIVATE -Wall -Wextra)
