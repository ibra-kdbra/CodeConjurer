find_package(GTest QUIET)
if(TARGET GTest::Main AND NOT TARGET GTest::gtest_main)
  # The name of the library before CMake 3.20.
  add_library(GTest::gtest_main INTERFACE IMPORTED)
  set_target_properties(GTest::gtest_main PROPERTIES INTERFACE_LINK_LIBRARIES GTest::Main)
endif()
if(GTest_FOUND)
  message(STATUS "POng: GoogleTest found")
else()
  message(STATUS "POng: GoogleTest not found (Debian, Ubuntu: libgtest-dev), version 1.14.0 is downloaded")
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  if(NOT TARGET GTest::gtest_main)
    add_library(GTest::gtest_main ALIAS gtest_main)
  endif()
endif()

include(GoogleTest)

add_executable(pong_tests
  ball_test.cpp
  game_test.cpp
  match_test.cpp
  options_test.cpp
  robot_test.cpp
  scene_test.cpp
  simulation_test.cpp
  tones_test.cpp
  view_test.cpp)
target_link_libraries(pong_tests PRIVATE pong_core GTest::gtest_main)
pong_warnings(pong_tests)
gtest_discover_tests(pong_tests)

# Has an effect only in a build with AddressSanitizer.
set(PONG_LEAKS "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/library_leaks.txt:print_suppressions=0")

# These start the finished program and look at what it writes and how it ends.
add_executable(pong_program_tests program_test.cpp)
target_link_libraries(pong_program_tests PRIVATE GTest::gtest_main)
target_compile_definitions(pong_program_tests PRIVATE PONG_PROGRAM="$<TARGET_FILE:pong>"
  PONG_HAS_WINDOW=$<BOOL:${PONG_HAS_WINDOW}>)
add_dependencies(pong_program_tests pong)
pong_warnings(pong_program_tests)
gtest_discover_tests(pong_program_tests PROPERTIES ENVIRONMENT "${PONG_LEAKS}")

if(PONG_HAS_WINDOW)
  # The window with the drivers of SDL that need neither a display nor a sound device.
  add_executable(pong_window_tests window_test.cpp)
  target_link_libraries(pong_window_tests PRIVATE pong_window GTest::gtest_main)
  pong_warnings(pong_window_tests)
  gtest_discover_tests(pong_window_tests)

  add_test(NAME Display.PlaysOnAVirtualDisplay
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/display_test.sh $<TARGET_FILE:pong>)
  set_tests_properties(Display.PlaysOnAVirtualDisplay PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60
    ENVIRONMENT "${PONG_LEAKS}")
endif()
