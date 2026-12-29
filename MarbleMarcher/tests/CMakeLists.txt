find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(WARNING "GoogleTest was not found: the tests are not built")
  return()
endif()
include(GoogleTest)

function(marble_test name)
  target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR})
  target_compile_definitions(${name} PRIVATE
    MARBLE_RUNS="${CMAKE_CURRENT_SOURCE_DIR}/runs"
    MARBLE_PROGRAM="$<TARGET_FILE:MarbleMarcher>")
  target_link_libraries(${name} PRIVATE GTest::gtest GTest::gtest_main)
endfunction()

add_executable(core_tests
  test_course.cpp
  test_courses.cpp
  test_landscape.cpp
  test_levels.cpp
  test_marble.cpp
  test_materials.cpp
  test_menu.cpp
  test_picture.cpp
  test_program.cpp
  test_replay.cpp
  test_sound.cpp
  test_store.cpp
  test_throw.cpp)
target_link_libraries(core_tests PRIVATE marble_tools)
marble_test(core_tests)
add_dependencies(core_tests MarbleMarcher)
gtest_discover_tests(core_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 1200)

# The tests with a window run on a virtual display if xvfb-run is there.
if(TARGET marble_window)
  add_executable(window_tests test_window.cpp)
  target_link_libraries(window_tests PRIVATE marble_window)
  marble_test(window_tests)
  add_dependencies(window_tests MarbleMarcher)
  find_program(XVFB_RUN xvfb-run)
  if(XVFB_RUN)
    add_test(NAME window COMMAND ${XVFB_RUN} -a -s "-screen 0 1280x720x24 -noreset"  # no reset between two tests, or the next one may find no display
             $<TARGET_FILE:window_tests>)
    set_tests_properties(window PROPERTIES TIMEOUT 600 ENVIRONMENT "SDL_VIDEODRIVER=x11;LIBGL_ALWAYS_SOFTWARE=1;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/leaks.supp:print_suppressions=0")
  else()
    message(STATUS "xvfb-run was not found: the tests with a window are built but not part of ctest")
  endif()
endif()
