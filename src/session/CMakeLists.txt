# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Threads REQUIRED)
add_library(russet-links STATIC links.cpp starting.cpp)
target_link_libraries(russet-links PUBLIC russet-installer Threads::Threads)
target_compile_options(russet-links PRIVATE -Wall -Wextra)

add_executable(russet-session main.cpp boot.cpp namespace.cpp)
target_link_libraries(russet-session PRIVATE russet-links)
target_compile_options(russet-session PRIVATE -Wall -Wextra)
