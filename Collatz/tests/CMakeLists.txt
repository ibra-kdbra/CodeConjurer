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
include(GoogleTest)

add_executable(hailstone-tests
  natural_test.cpp number_text_test.cpp process.cpp program_test.cpp random_start_test.cpp scan_test.cpp
  trajectory_test.cpp)
target_compile_options(hailstone-tests PRIVATE -Wall -Wextra)
target_compile_definitions(hailstone-tests PRIVATE
  PROGRAM_PATH="$<TARGET_FILE:hailstone-program>" PROGRAM_VERSION="${PROJECT_VERSION}")
target_link_libraries(hailstone-tests PRIVATE hailstone GTest::gtest_main)
add_dependencies(hailstone-tests hailstone-program)
gtest_discover_tests(hailstone-tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  add_executable(natural-calculator natural_calculator.cpp)
  target_compile_options(natural-calculator PRIVATE -Wall -Wextra)
  target_link_libraries(natural-calculator PRIVATE hailstone)
  add_test(NAME compare_with_python COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/compare_with_python.py
    $<TARGET_FILE:natural-calculator> $<TARGET_FILE:hailstone-program>)
else()
  # Shows up as "Skipped" in the test report instead of being missing silently.
  add_test(NAME compare_with_python COMMAND ${CMAKE_COMMAND} -E echo "SKIPPED: python3 was not found")
  set_tests_properties(compare_with_python PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED")
endif()

set(sanitizer_flags "")
if(HAILSTONE_SANITIZE)
  set(sanitizer_flags "-fsanitize=${HAILSTONE_SANITIZE}")
endif()
add_test(NAME installed_package COMMAND ${CMAKE_COMMAND}
  -DBUILD_DIR=${PROJECT_BINARY_DIR} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/package
  -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/package-check -DCONFIG=$<CONFIG> -DCOMPILER=${CMAKE_CXX_COMPILER}
  -DFLAGS=${sanitizer_flags} -P ${CMAKE_CURRENT_SOURCE_DIR}/package/check.cmake)
set_tests_properties(compare_with_python installed_package PROPERTIES TIMEOUT 300)
