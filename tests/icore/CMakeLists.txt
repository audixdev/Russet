# SPDX-License-Identifier: GPL-3.0-or-later
set(RUSSET_IDROID "$ENV{RUSSET_IDROID}" CACHE PATH "iDroid source tree, x86Sim's fork: its host tests")
if(EXISTS "${RUSSET_IDROID}/tests/host")
  add_test(NAME icore.upstream-host-tests
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/upstream_host_tests.py ${RUSSET_IDROID} ${PROJECT_SOURCE_DIR}/icore
            ${CMAKE_CURRENT_BINARY_DIR}/upstream)
  set_tests_properties(icore.upstream-host-tests PROPERTIES TIMEOUT 600 LABELS slow PROCESSORS 12)
endif()

add_test(NAME icore.macos-programs
  COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/macos_programs.sh $<TARGET_FILE:russet-session> $<TARGET_FILE:icore>)
set_tests_properties(icore.macos-programs PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
