# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network Svg DBus)
add_library(russet-launcher STATIC appmenu.cpp drive.cpp mac.cpp report.cpp settings.cpp updates.cpp window.cpp mac.hpp updates.hpp window.hpp)
set_target_properties(russet-launcher PROPERTIES AUTOMOC ON)
qt_add_resources(russet-launcher branding PREFIX "/" BASE "${PROJECT_SOURCE_DIR}" FILES
  ${PROJECT_SOURCE_DIR}/packaging/io.github.audixdev.Russet.svg
  ${PROJECT_SOURCE_DIR}/packaging/io.github.audixdev.Russet.desktop
  ${PROJECT_SOURCE_DIR}/branding/wordmark-dark.svg
  ${PROJECT_SOURCE_DIR}/branding/wordmark-light.svg)
target_link_libraries(russet-launcher PUBLIC russet-installer russet-common Qt6::Widgets Qt6::Network PRIVATE Qt6::Svg Qt6::DBus)
target_compile_options(russet-launcher PRIVATE -Wall -Wextra)

add_executable(russet main.cpp)
target_link_libraries(russet PRIVATE russet-launcher)
target_compile_options(russet PRIVATE -Wall -Wextra)
