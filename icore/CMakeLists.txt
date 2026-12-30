# SPDX-License-Identifier: GPL-3.0-or-later
# iCore, Russet's kernel layer: iDroid's ikernel, from x86Sim's fork (UPSTREAM.md). A static program: it owns its
# address space, so that the guest's memory can be the host's at the same addresses. Follows iDroid's CMakeLists.txt.
file(GLOB ICORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
# avc.cpp and entry.S run guest code directly, on arm64 hosts only; avc_image.cpp is guest code, built below.
list(FILTER ICORE_SOURCES EXCLUDE REGEX "/(avc|avc_image)\\.cpp$")
add_executable(icore ${ICORE_SOURCES})
target_include_directories(icore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(icore PRIVATE -Wall -Wextra -Wno-unused-parameter -fno-exceptions -fno-rtti
  -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-omit-frame-pointer)
target_link_libraries(icore PRIVATE dynarmic)

# The code iCore puts into each macOS process
find_program(RUSSET_CLANGXX NAMES clang++-unwrapped clang++ REQUIRED)
find_program(RUSSET_OBJCOPY NAMES llvm-objcopy REQUIRED)
set(src ${CMAKE_CURRENT_SOURCE_DIR})
add_custom_command(
  OUTPUT avc_image.bin
  COMMAND ${RUSSET_CLANGXX} --target=aarch64-none-elf -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter
          -ffreestanding -nostdlib -fno-exceptions -fno-rtti -fno-stack-protector -fno-asynchronous-unwind-tables
          -ffixed-x18 -mno-outline-atomics -fuse-ld=lld -Wl,-e,0 -Wl,-T,${src}/avc_image.ld
          ${src}/avc_image.cpp -o avc_image.elf
  COMMAND ${RUSSET_OBJCOPY} -O binary avc_image.elf avc_image.bin
  DEPENDS ${src}/avc_image.cpp ${src}/avc_image.ld ${src}/avc.cpp ${src}/avc_guest.h
  VERBATIM)
set_source_files_properties(jit.cpp PROPERTIES
  COMPILE_OPTIONS "-mcx16"
  OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/avc_image.bin
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_BINARY_DIR})

# iCore keeps its own record of what is mapped where.
target_link_options(icore PRIVATE -static
  -Wl,--wrap=mmap -Wl,--wrap=munmap -Wl,--wrap=mprotect -Wl,--wrap=mremap)
if(DEFINED ENV{RUSSET_STATIC_LIBC})  # Nix keeps the static C library apart
  target_link_directories(icore PRIVATE $ENV{RUSSET_STATIC_LIBC}/lib)
endif()
