# CONFIG: the module of CMake before 3.20 gives the targets other names.
find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
  message(STATUS "GoogleTest was not found on this system and will be downloaded")
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

find_program(REGAUTO_DOT dot DOC "Graphviz, used by the tests to check the Graphviz output")
if(NOT REGAUTO_DOT)
  message(STATUS "Graphviz was not found: the tests check the syntax of its input only")
endif()

add_executable(regauto_tests
  agreement_test.cpp
  alphabet_test.cpp
  cli_test.cpp
  compare_test.cpp
  convert_test.cpp
  limits_test.cpp
  match_test.cpp
  minimize_test.cpp
  pattern_test.cpp
  reference.cpp
  reference.hpp
  render_test.cpp
  scratch_file.hpp
  text_test.cpp
)
regauto_settings(regauto_tests)
target_link_libraries(regauto_tests PRIVATE regauto_cli GTest::gtest_main)
if(REGAUTO_DOT)
  target_compile_definitions(regauto_tests PRIVATE REGAUTO_DOT="${REGAUTO_DOT}")
endif()
# The parameters are expressions full of characters that are special to CMake, so the tests are named by number.
gtest_discover_tests(regauto_tests NO_PRETTY_VALUES DISCOVERY_TIMEOUT 60)

# What only shows in a real process: exit status, redirected files and pipes.
add_test(NAME Program.InputOutputAndExitStatus
  COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:regauto_program> -DWORK=${CMAKE_CURRENT_BINARY_DIR}/program_test
          -P ${CMAKE_CURRENT_SOURCE_DIR}/program_test.cmake)
add_test(NAME Program.Example COMMAND regauto_example)
set_tests_properties(Program.Example PROPERTIES PASS_REGULAR_EXPRESSION "differs, for example on \"BUG-10000\"")

# Installs the library and uses it from a project of its own, the way another program would.
add_test(NAME Package.CanBeInstalledAndFound
  COMMAND ${CMAKE_COMMAND} -DBUILD=${PROJECT_BINARY_DIR} -DSOURCE=${PROJECT_SOURCE_DIR} -DCONFIG=$<CONFIG>
          -DWORK=${CMAKE_CURRENT_BINARY_DIR}/package_test
          -DCONSUMER=${CMAKE_CURRENT_SOURCE_DIR}/package -DCOMPILER=${CMAKE_CXX_COMPILER} -DFLAGS=${CMAKE_CXX_FLAGS}
          -DGENERATOR=${CMAKE_GENERATOR} -P ${CMAKE_CURRENT_SOURCE_DIR}/package_test.cmake)
