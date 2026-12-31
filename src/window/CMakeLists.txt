# SPDX-License-Identifier: GPL-3.0-or-later

add_library(russet-panel-link STATIC panel.cpp)
target_include_directories(russet-panel-link PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(russet-panel-link PUBLIC russet-links)
target_compile_options(russet-panel-link PRIVATE -Wall -Wextra)

add_library(russet-capture STATIC capture.cpp)
target_include_directories(russet-capture PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_compile_options(russet-capture PRIVATE -Wall -Wextra)

add_executable(russet-window main.cpp)
target_link_libraries(russet-window PRIVATE russet-panel-link russet-capture russet-common SDL3::SDL3)
target_compile_options(russet-window PRIVATE -Wall -Wextra -Wno-c23-extensions --embed-dir=${PROJECT_SOURCE_DIR}/packaging)
