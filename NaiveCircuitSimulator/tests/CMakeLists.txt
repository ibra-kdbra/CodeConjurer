find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(STATUS "GoogleTest is not installed: downloading version 1.14.0")
  include(FetchContent)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  FetchContent_MakeAvailable(googletest)
elseif(NOT TARGET GTest::gtest_main)
  # CMake before version 3.20 knows the library under another name.
  add_library(GTest::gtest_main INTERFACE IMPORTED)
  set_target_properties(GTest::gtest_main PROPERTIES INTERFACE_LINK_LIBRARIES GTest::Main)
endif()
find_package(Threads REQUIRED)
include(GoogleTest)

add_executable(nodewise-tests
  circuit_test.cpp
  concurrency_test.cpp
  hostile_test.cpp
  linear_algebra_test.cpp
  netlist_test.cpp
  operating_point_test.cpp
  property_test.cpp
  quantity_test.cpp
  structure_test.cpp
  sweep_test.cpp
  transient_test.cpp)
target_compile_options(nodewise-tests PRIVATE -Wall -Wextra -ffp-contract=off)
target_include_directories(nodewise-tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(nodewise-tests PRIVATE nodewise GTest::gtest_main Threads::Threads)
gtest_discover_tests(nodewise-tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

add_executable(nodewise-editor-tests editor_test.cpp)
target_compile_options(nodewise-editor-tests PRIVATE -Wall -Wextra)
target_link_libraries(nodewise-editor-tests PRIVATE nodewise-editor-core GTest::gtest_main)
gtest_discover_tests(nodewise-editor-tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

add_executable(nodewise-program-tests process.cpp program_test.cpp)
target_compile_options(nodewise-program-tests PRIVATE -Wall -Wextra)
target_compile_definitions(nodewise-program-tests PRIVATE
  PROGRAM_PATH="$<TARGET_FILE:nodewise-program>" PROGRAM_VERSION="${PROJECT_VERSION}"
  EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
target_link_libraries(nodewise-program-tests PRIVATE GTest::gtest_main Threads::Threads)
add_dependencies(nodewise-program-tests nodewise-program)
if(TARGET nodewise-editor)
  target_sources(nodewise-program-tests PRIVATE editor_program_test.cpp)
  target_compile_definitions(nodewise-program-tests PRIVATE EDITOR_PATH="$<TARGET_FILE:nodewise-editor>")
  add_dependencies(nodewise-program-tests nodewise-editor)
endif()
gtest_discover_tests(nodewise-program-tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

set(sanitizer_flags "")
if(NODEWISE_SANITIZE)
  set(sanitizer_flags "-fsanitize=${NODEWISE_SANITIZE}")
endif()
add_test(NAME installed_package COMMAND ${CMAKE_COMMAND}
  -DBUILD_DIR=${PROJECT_BINARY_DIR} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/package
  -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/package-check -DCONFIG=$<CONFIG> -DCOMPILER=${CMAKE_CXX_COMPILER}
  -DFLAGS=${sanitizer_flags} -P ${CMAKE_CURRENT_SOURCE_DIR}/package/check.cmake)
set_tests_properties(installed_package PROPERTIES TIMEOUT 300)
