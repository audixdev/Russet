# SPDX-License-Identifier: GPL-3.0-or-later
add_test(NAME repo.no-apple-files-or-secrets
  COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/repo/check_tracked_files.sh ${PROJECT_SOURCE_DIR})
add_test(NAME repo.gitignore
  COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/repo/check_gitignore.sh ${PROJECT_SOURCE_DIR})
set_tests_properties(repo.no-apple-files-or-secrets repo.gitignore PROPERTIES SKIP_RETURN_CODE 77)

add_executable(version-test common/version_test.cpp)
target_link_libraries(version-test PRIVATE russet-common)
add_test(NAME common.version COMMAND version-test)
add_subdirectory(arm64)

add_executable(installer-test install/installer_test.cpp)
target_include_directories(installer-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(installer-test PRIVATE russet-installer)
add_test(NAME install.installer COMMAND installer-test ${CMAKE_CURRENT_SOURCE_DIR}/install)
set_tests_properties(install.installer PROPERTIES TIMEOUT 120)
add_subdirectory(icore)

add_executable(capture-test window/capture_test.cpp)
target_include_directories(capture-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(capture-test PRIVATE russet-capture)
add_test(NAME window.capture COMMAND capture-test)

add_executable(starting-test session/starting_test.cpp)
target_include_directories(starting-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(starting-test PRIVATE russet-links)
add_test(NAME session.starting COMMAND starting-test)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_library(RUSSET_X11 X11)
if(RUSSET_X11)
  add_test(NAME window.release-keys
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/window/window_test.py $<TARGET_FILE:russet-window> ${RUSSET_X11})
  set_tests_properties(window.release-keys PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
endif()

add_executable(launcher-test launcher/launcher_test.cpp)
target_include_directories(launcher-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(launcher-test PRIVATE russet-launcher)
add_test(NAME launcher.launcher COMMAND launcher-test)
set_tests_properties(launcher.launcher PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

add_test(NAME session.boot COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/session/boot.sh $<TARGET_FILE:russet-session>)
set_tests_properties(session.boot PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 400 RUN_SERIAL TRUE)
