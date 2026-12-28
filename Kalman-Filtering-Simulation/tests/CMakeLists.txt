find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(STATUS "kfs: GoogleTest is not installed, downloading version 1.14.0")
  include(FetchContent)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_executable(kfs_tests
  accuracy_test.cpp
  gaussian_test.cpp
  linear_filter_test.cpp
  pose_filter_test.cpp
  program_test.cpp
  random_test.cpp
  scenario_test.cpp
  sensors_test.cpp
  simulation_test.cpp
  support.cpp
  vehicle_test.cpp
  viewer_test.cpp)
target_include_directories(kfs_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(kfs_tests PRIVATE kfs_view_parts GTest::gtest_main)
target_compile_definitions(kfs_tests PRIVATE KFSIM="$<TARGET_FILE:kfsim>")
add_dependencies(kfs_tests kfsim)
if(TARGET kfview)
  target_compile_definitions(kfs_tests PRIVATE KFVIEW="$<TARGET_FILE:kfview>")
  add_dependencies(kfs_tests kfview)
endif()
# Sanitizers make everything several times slower; some tests then take fewer seeds.
if(KFS_SANITIZE)
  target_compile_definitions(kfs_tests PRIVATE KFS_SANITIZED)
endif()
kfs_warnings(kfs_tests)

gtest_discover_tests(kfs_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 300)
