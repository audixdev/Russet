# SPDX-License-Identifier: GPL-3.0-or-later
# Static arm64 Linux programs under the translator. expected/ holds what qemu-aarch64 11.1.2's user mode, another
# implementation of the processor, prints for the same programs.
set(RUSSET_ARM64_CC "$ENV{RUSSET_ARM64_CC}" CACHE FILEPATH "C compiler for static arm64 Linux programs")
if(NOT RUSSET_ARM64_CC)
  message(STATUS "RUSSET_ARM64_CC is not set: no arm64 tests")
  return()
endif()

function(arm64_program name source)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${name})
  add_custom_command(OUTPUT ${out}
    COMMAND ${RUSSET_ARM64_CC} -O2 -Wall ${ARGN} ${CMAKE_CURRENT_SOURCE_DIR}/${source} -o ${out} -lm
    DEPENDS ${source} VERBATIM)
  add_custom_target(arm64-${name} ALL DEPENDS ${out})
endfunction()

function(arm64_test name program expected code)
  add_test(NAME arm64.${name}
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/run_case.sh $<TARGET_FILE:arm64-run> ${CMAKE_CURRENT_BINARY_DIR}/${program}
            ${CMAKE_CURRENT_SOURCE_DIR}/expected/${expected}.txt ${code} ${ARGN})
  set_tests_properties(arm64.${name} PROPERTIES TIMEOUT 60)
endfunction()

foreach(name start files floats signals selfmodify)
  arm64_program(${name} ${name}.c -static)
endforeach()
# A static-pie one too: it is loaded wherever there is room, and relocates itself.
arm64_program(start-pie start.c -static-pie -fPIE)
arm64_program(threads-llsc threads.c -static -march=armv8-a -mno-outline-atomics)
arm64_program(threads-lse threads.c -static -march=armv8.1-a)

arm64_test(start start start 42 one "two words")
arm64_test(start-pie start-pie start 42 one "two words")
foreach(name files floats signals selfmodify)
  arm64_test(${name} ${name} ${name} 0)
endforeach()
arm64_test(threads-llsc threads-llsc threads 0)
arm64_test(threads-lse threads-lse threads 0)

# What it cannot run, it says so about.
add_test(NAME arm64.refuses-x86 COMMAND arm64-run $<TARGET_FILE:arm64-run>)
set_tests_properties(arm64.refuses-x86 PROPERTIES PASS_REGULAR_EXPRESSION "not a 64-bit arm64 program")
