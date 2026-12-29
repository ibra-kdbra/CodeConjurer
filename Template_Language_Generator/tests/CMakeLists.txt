find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)  # "install" copies only cgen
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

# Tests of the core, without files and processes.
add_executable(core_tests
  filters_test.cpp
  license_test.cpp
  name_test.cpp
  options_test.cpp
  project_test.cpp
  prompt_test.cpp
  template_test.cpp
  text_test.cpp)
target_link_libraries(core_tests PRIVATE cgen_app GTest::gtest_main)
gtest_discover_tests(core_tests DISCOVERY_TIMEOUT 60)

# Tests that run the finished program.
add_executable(program_tests
  support.cpp
  command_test.cpp
  files_test.cpp
  git_test.cpp
  questions_test.cpp
  template_directory_test.cpp)
target_link_libraries(program_tests PRIVATE cgen_app GTest::gtest_main)
target_compile_definitions(program_tests PRIVATE CGEN_PROGRAM="$<TARGET_FILE:cgen>")
add_dependencies(program_tests cgen)
gtest_discover_tests(program_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

# Tests that build the generated projects.
add_executable(build_tests support.cpp build_test.cpp)
target_link_libraries(build_tests PRIVATE cgen_app GTest::gtest_main)
target_compile_definitions(build_tests PRIVATE CGEN_PROGRAM="$<TARGET_FILE:cgen>"
  FULL_MATRIX=$<BOOL:${CGEN_FULL_MATRIX}>)
add_dependencies(build_tests cgen)
gtest_discover_tests(build_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 300)
