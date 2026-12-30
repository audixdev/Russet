# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.28)
project(russet VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
  message(FATAL_ERROR "Russet runs on x86-64 Linux only")
endif()

include(CTest)

# Upstream sources: the dev shell and the package name them (flake.nix)
set(RUSSET_DYNARMIC "$ENV{RUSSET_DYNARMIC}" CACHE PATH "dynarmic source tree, x86Sim's fork")
if(NOT EXISTS "${RUSSET_DYNARMIC}/CMakeLists.txt")
  message(FATAL_ERROR "RUSSET_DYNARMIC names no dynarmic source tree: run inside tools/dev.sh")
endif()
set(DYNARMIC_TESTS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_FRONTENDS A64 CACHE STRING "" FORCE)
set(DYNARMIC_USE_BUNDLED_EXTERNALS ON CACHE BOOL "" FORCE)
set(DYNARMIC_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
add_subdirectory(${RUSSET_DYNARMIC} dynarmic EXCLUDE_FROM_ALL SYSTEM)

find_package(SDL3 3.4 REQUIRED CONFIG)

add_subdirectory(src)
add_subdirectory(icore)
add_subdirectory(tools/arm64-run)
add_subdirectory(tools/panel)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

# russet-session and the launcher look for the other parts in libexec/russet (nix/russet.nix adds those built elsewhere).
include(GNUInstallDirs)
install(TARGETS russet russet-session russet-install RUNTIME DESTINATION bin)
install(TARGETS icore RUNTIME DESTINATION libexec/russet)
install(PROGRAMS $<TARGET_FILE:russet-window> DESTINATION libexec/russet RENAME window)
install(FILES packaging/io.github.audixdev.Russet.desktop DESTINATION share/applications)
install(FILES packaging/io.github.audixdev.Russet.svg DESTINATION share/icons/hicolor/scalable/apps)
install(FILES LICENSE NOTICE UPSTREAM.md DESTINATION share/doc/russet)
