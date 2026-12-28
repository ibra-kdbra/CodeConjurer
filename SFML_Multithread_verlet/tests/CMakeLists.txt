find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(STATUS "verlet: GoogleTest is not installed, downloading version 1.14.0")
  include(FetchContent)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_executable(verlet_tests
  contact_test.cpp
  grid_test.cpp
  motion_test.cpp
  pool_test.cpp
  program_test.cpp
  same_bits_test.cpp
  scene_test.cpp
  viewer_parts_test.cpp)
target_include_directories(verlet_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(verlet_tests PRIVATE verlet_apps verlet_view_parts GTest::gtest_main)
target_compile_definitions(verlet_tests PRIVATE
  VERLET_RUN="$<TARGET_FILE:verlet-run>"
  VERLET_BENCH="$<TARGET_FILE:verlet-bench>")
add_dependencies(verlet_tests verlet-run verlet-bench)

# The viewer needs a display. xvfb-run provides one that exists only in memory.
find_program(XVFB_RUN xvfb-run)
if(TARGET verlet-view)
  target_compile_definitions(verlet_tests PRIVATE VERLET_VIEW="$<TARGET_FILE:verlet-view>")
  add_dependencies(verlet_tests verlet-view)
  if(XVFB_RUN)
    target_compile_definitions(verlet_tests PRIVATE XVFB_RUN="${XVFB_RUN}")
  endif()
endif()
# Sanitizers make everything several times slower; the tests then use fewer discs.
if(VERLET_SANITIZE)
  target_compile_definitions(verlet_tests PRIVATE VERLET_SANITIZED)
endif()
verlet_warnings(verlet_tests)

gtest_discover_tests(verlet_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 300)

# 12,000 discs, 10 seconds of simulated time. "ctest -LE slow" leaves it out.
add_executable(verlet_slow_tests deep_pile_test.cpp)
target_link_libraries(verlet_slow_tests PRIVATE verlet GTest::gtest_main)
if(VERLET_SANITIZE)
  target_compile_definitions(verlet_slow_tests PRIVATE VERLET_SANITIZED)
endif()
verlet_warnings(verlet_slow_tests)
gtest_discover_tests(verlet_slow_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 600 LABELS slow)
