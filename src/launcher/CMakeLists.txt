# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network)
add_library(russet-launcher STATIC mac.cpp settings.cpp updates.cpp window.cpp mac.hpp updates.hpp window.hpp)
set_target_properties(russet-launcher PROPERTIES AUTOMOC ON)
target_link_libraries(russet-launcher PUBLIC russet-installer russet-common Qt6::Widgets Qt6::Network)
target_compile_options(russet-launcher PRIVATE -Wall -Wextra)

add_executable(russet main.cpp)
target_link_libraries(russet PRIVATE russet-launcher)
target_compile_options(russet PRIVATE -Wall -Wextra)
