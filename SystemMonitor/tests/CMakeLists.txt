# CONFIG: the module of CMake before 3.20 gives the targets other names.
find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
  # Nothing is downloaded: the program itself needs no package, and the tests are left out.
  message(WARNING "GoogleTest was not found, so the tests are not built (Debian and Ubuntu: libgtest-dev)")
  return()
endif()
include(GoogleTest)

add_library(monitor_test_support STATIC
  support/fake_system.cpp
  support/pty_program.cpp
  support/virtual_terminal.cpp
)
target_include_directories(monitor_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(monitor_test_support PUBLIC monitor_core GTest::gtest_main)
monitor_warnings(monitor_test_support)

# A program that only uses the terminal, and ends in different ways.
add_executable(session_probe support/session_probe.cpp)
target_link_libraries(session_probe PRIVATE monitor_terminal)
monitor_warnings(session_probe)

function(monitor_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE monitor_test_support)
  target_compile_definitions(${name} PRIVATE
    MONITOR_PROGRAM="$<TARGET_FILE:monitor>" SESSION_PROBE="$<TARGET_FILE:session_probe>")
  monitor_warnings(${name})
  # The time limit only ends a test that hangs.
  gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 180)
endfunction()

monitor_test(term_tests term/canvas_test.cpp term/keys_test.cpp term/line_editor_test.cpp term/session_test.cpp
  term/terminal_type_test.cpp term/text_test.cpp)
monitor_test(value_tests values/arrangement_test.cpp values/damage_test.cpp values/formats_test.cpp values/reader_test.cpp
  values/sampler_test.cpp values/units_test.cpp)
monitor_test(picture_tests picture/monitor_test.cpp picture/report_test.cpp picture/view_test.cpp)
monitor_test(program_tests program/command_line_test.cpp program/live_test.cpp program/terminal_test.cpp)
add_dependencies(program_tests monitor)
add_dependencies(term_tests session_probe)

add_test(NAME Pitfalls.HaveTheirTests COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_pitfalls.cmake)
