# CONFIG: the module of CMake before 3.20 gives the targets other names.
find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
  # Nothing is downloaded: the program itself needs no package, and the tests are left out.
  message(WARNING "GoogleTest was not found, so the tests are not built (Debian and Ubuntu: libgtest-dev)")
  return()
endif()
include(GoogleTest)

add_library(tfm_test_support STATIC
  support/app_rig.cpp
  support/fenced_os.cpp
  support/pty_program.cpp
  support/sandbox.cpp
  support/special_os.cpp
  support/virtual_terminal.cpp
)
target_include_directories(tfm_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tfm_test_support PUBLIC tfm_core GTest::gtest_main)
tfm_warnings(tfm_test_support)

# A program that only uses the terminal, and ends in different ways.
add_executable(session_probe support/session_probe.cpp)
target_link_libraries(session_probe PRIVATE tfm_terminal)
tfm_warnings(session_probe)

function(tfm_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE tfm_test_support)
  target_compile_definitions(${name} PRIVATE
    TFM_PROGRAM="$<TARGET_FILE:tfm>" SESSION_PROBE="$<TARGET_FILE:session_probe>")
  tfm_warnings(${name})
  # The time limit only ends a test that hangs.
  gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 180)
endfunction()

tfm_test(term_tests term/canvas_test.cpp term/keys_test.cpp term/line_editor_test.cpp term/session_test.cpp
  term/terminal_type_test.cpp term/text_test.cpp)
tfm_test(file_tests files/paths_test.cpp files/preview_test.cpp files/transfer_test.cpp files/trash_test.cpp)
tfm_test(model_tests model/browser_test.cpp model/operations_test.cpp model/permissions_test.cpp)
tfm_test(ui_tests ui/app_test.cpp ui/commands_test.cpp ui/random_test.cpp
  ui/threads_test.cpp ui/view_test.cpp)
tfm_test(program_tests program/command_line_test.cpp program/terminal_test.cpp)
add_dependencies(term_tests session_probe)
add_dependencies(program_tests tfm)

add_test(NAME Pitfalls.HaveTheirTests COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_pitfalls.cmake)
