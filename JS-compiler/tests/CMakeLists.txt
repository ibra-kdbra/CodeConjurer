find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(STATUS "GoogleTest is not installed, fetching it")
  include(FetchContent)
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_library(jsteps_generator STATIC generator.cpp)
add_executable(random_programs random_programs.cpp)
target_link_libraries(random_programs PRIVATE jsteps_generator)

add_executable(jsteps_tests
  bytecode_test.cpp
  command_line_test.cpp
  language_test.cpp
  limits_test.cpp
  malformed_test.cpp
  programs_test.cpp
  support.cpp
  syntax_test.cpp)
target_link_libraries(jsteps_tests PRIVATE jsteps_core jsteps_generator GTest::gtest_main)
add_dependencies(jsteps_tests jsteps)
target_compile_definitions(jsteps_tests PRIVATE
  JSTEPS_PROGRAM="$<TARGET_FILE:jsteps>"
  JSTEPS_VERSION="${PROJECT_VERSION}"
  JSTEPS_TEST_PROGRAMS="${CMAKE_CURRENT_SOURCE_DIR}/programs"
  JSTEPS_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
  JSTEPS_SOURCE="${PROJECT_SOURCE_DIR}"
  # Fewer rounds where every step costs more.
  JSTEPS_SLOW_BUILD=$<IF:$<OR:$<CONFIG:Debug>,$<BOOL:${JSTEPS_SHORT_TESTS}>>,1,0>)

foreach(target jsteps_generator random_programs jsteps_tests)
  target_compile_features(${target} PUBLIC cxx_std_17)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

gtest_discover_tests(jsteps_tests NO_PRETTY_VALUES DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 300)

# Other programs as referees. Status 77 means that something is missing.
find_program(NODE_EXECUTABLE node)
if(NODE_EXECUTABLE)
  add_test(NAME referee.node_programs
    COMMAND ${NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/compare_with_node.js
            $<TARGET_FILE:jsteps> ${CMAKE_CURRENT_SOURCE_DIR}/programs ${PROJECT_SOURCE_DIR}/examples)
  set(random_folder ${CMAKE_CURRENT_BINARY_DIR}/random_programs_for_node)
  file(MAKE_DIRECTORY ${random_folder})
  add_test(NAME referee.make_random_programs
    COMMAND random_programs ${random_folder} 1 150)
  add_test(NAME referee.node_random_programs
    COMMAND ${NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/compare_with_node.js
            $<TARGET_FILE:jsteps> ${random_folder})
  add_test(NAME referee.acorn_trees
    COMMAND ${NODE_EXECUTABLE} --expose-internals ${CMAKE_CURRENT_SOURCE_DIR}/compare_with_acorn.js
            $<TARGET_FILE:jsteps> ${CMAKE_CURRENT_SOURCE_DIR}/programs ${random_folder})
  set_tests_properties(referee.make_random_programs PROPERTIES FIXTURES_SETUP random_programs)
  set_tests_properties(referee.node_random_programs referee.acorn_trees PROPERTIES FIXTURES_REQUIRED random_programs)
  set_tests_properties(referee.acorn_trees PROPERTIES SKIP_RETURN_CODE 77)
else()
  message(STATUS "node is not installed, the comparison with it is left out")
endif()
