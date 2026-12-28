# Shared by the whole project and by each category that is built alone.

include_guard(GLOBAL)

set(PATTERNS_ROOT ${CMAKE_CURRENT_LIST_DIR}/.. CACHE INTERNAL "")
get_filename_component(PATTERNS_ROOT ${PATTERNS_ROOT} ABSOLUTE)
set(PATTERNS_ROOT ${PATTERNS_ROOT} CACHE INTERNAL "")

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

option(BUILD_SHARED_LIBS "Build shared instead of static libraries" OFF)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

# Everything that runs lies in one folder, so that Windows finds the shared libraries next to the program.
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()

include(CTest)
if(BUILD_TESTING)
  find_package(GTest QUIET)
  if(GTest_FOUND OR GTEST_FOUND)
    include(GoogleTest)
    set(PATTERNS_UNIT_TESTS ON)
  else()
    set(PATTERNS_UNIT_TESTS OFF)
    message(STATUS "GoogleTest was not found: the unit tests are left out, the outputs of the program are still tested")
  endif()
endif()

# Warnings for the code of this project only, never for a program that uses the headers.
function(patterns_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8 /permissive-)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
  endif()
endfunction()

# patterns_unit_tests(NAME LIBRARIES a b SOURCES x.cpp y.cpp): does nothing without GoogleTest.
function(patterns_unit_tests name)
  cmake_parse_arguments(TESTS "" "" "LIBRARIES;SOURCES" ${ARGN})
  if(NOT BUILD_TESTING OR NOT PATTERNS_UNIT_TESTS)
    return()
  endif()
  add_executable(${name} ${TESTS_SOURCES})
  target_link_libraries(${name} PRIVATE ${TESTS_LIBRARIES} GTest::GTest GTest::Main)
  patterns_warnings(${name})
  # The time limit is for tests that hang; with a sanitizer some of them need long. The settings of the person who
  # runs the tests must not change them; see creational/singleton.hpp.
  gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 300 ENVIRONMENT "PATTERNS_LOOK=")
endfunction()

# add_pattern_program(CATEGORIES...): the program with the lessons of these categories.
function(add_pattern_program)
  set(LESSON_INCLUDES "")
  set(LESSON_CALLS "")
  foreach(category IN LISTS ARGN)
    string(APPEND LESSON_INCLUDES "#include \"${category}/lessons.hpp\"\n")
    string(APPEND LESSON_CALLS "${category}_lessons(), ")
  endforeach()
  configure_file(${PATTERNS_ROOT}/program/lessons.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/lessons.hpp @ONLY)
  add_executable(patterns ${PATTERNS_ROOT}/program/main.cpp)
  target_include_directories(patterns PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  foreach(category IN LISTS ARGN)
    target_link_libraries(patterns PRIVATE patterns_${category})
  endforeach()
  patterns_warnings(patterns)
endfunction()

# test_pattern_outputs(CATEGORY NAMES...): `patterns run NAME` has to write exactly the stored text.
function(test_pattern_outputs category)
  foreach(name IN LISTS ARGN)
    string(REPLACE "_" "-" pattern ${name})
    add_test(NAME output.${pattern}
      COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:patterns>
        -DARGUMENTS=run,${pattern}
        -DEXPECTED=${PATTERNS_ROOT}/${category}/expected/${name}.txt
        -DACTUAL=${CMAKE_CURRENT_BINARY_DIR}/${name}.actual.txt
        -P ${PATTERNS_ROOT}/tests/compare_output.cmake)
    set_tests_properties(output.${pattern} PROPERTIES TIMEOUT 60)
  endforeach()
endfunction()

# Checks the commands and links in a README. Its commands need a shell.
function(test_readme name file)
  if(NOT BUILD_TESTING OR WIN32)
    return()
  endif()
  if(NOT TARGET readme_check)
    add_executable(readme_check ${PATTERNS_ROOT}/tests/readme_check.cpp)
    patterns_warnings(readme_check)
  endif()
  add_test(NAME readme.${name}
    COMMAND ${CMAKE_COMMAND} -E env --unset=PATTERNS_LOOK
      $<TARGET_FILE:readme_check> ${file} ${PATTERNS_ROOT} $<TARGET_FILE_DIR:patterns> ${CMAKE_CURRENT_BINARY_DIR}/readme.${name})
  set_tests_properties(readme.${name} PROPERTIES TIMEOUT 60)
endfunction()

# add_pattern_category(NAME PATTERNS...): library with the examples, their tests and, if this
# category is built alone, the program with only these patterns.
function(add_pattern_category category)
  if(NOT TARGET patterns_common)
    add_subdirectory(${PATTERNS_ROOT}/common ${CMAKE_CURRENT_BINARY_DIR}/common)
  endif()

  set(sources lessons.cpp ${ARGN})
  set(tests ${ARGN})
  list(TRANSFORM sources APPEND .cpp REGEX "^[a-z_]+$")
  list(TRANSFORM tests REPLACE "(.+)" "tests/\\1_test.cpp")
  add_library(patterns_${category} ${sources} ${CATEGORY_EXTRA_SOURCES})
  target_link_libraries(patterns_${category} PUBLIC patterns_common)
  patterns_warnings(patterns_${category})
  patterns_unit_tests(${category}_tests LIBRARIES patterns_${category} SOURCES ${tests} ${CATEGORY_EXTRA_TESTS})

  if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_pattern_program(${category})
    if(BUILD_TESTING)
      test_pattern_outputs(${category} ${ARGN})
      test_readme(${category} ${CMAKE_CURRENT_SOURCE_DIR}/README.md)
    endif()
  endif()
endfunction()
