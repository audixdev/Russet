# SPDX-License-Identifier: GPL-3.0-or-later
find_package(CURL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)
add_library(russet-installer STATIC files.cpp firmware.cpp installer.cpp source.cpp zip.cpp)
target_include_directories(russet-installer PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(russet-installer PRIVATE CURL::libcurl ZLIB::ZLIB PUBLIC Threads::Threads)
target_compile_options(russet-installer PRIVATE -Wall -Wextra)

add_executable(russet-install main.cpp)
target_link_libraries(russet-install PRIVATE russet-installer)
target_compile_options(russet-install PRIVATE -Wall -Wextra)
