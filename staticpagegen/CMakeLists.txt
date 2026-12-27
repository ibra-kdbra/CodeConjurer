cmake_minimum_required(VERSION 3.16...3.28)

# The version is written down once, in the source.
file(STRINGS src/platform.h version_line REGEX "^#define PROGRAM_VERSION ")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" program_version "${version_line}")
project(staticpagegen VERSION ${program_version} DESCRIPTION "Publishes a directory tree as static pages" LANGUAGES C)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/platform.h)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(staticpagegen_core STATIC
  src/files.c
  src/mem.c
  src/options.c
  src/publish.c
  src/report.c
  src/source.c
  src/state.c
  src/template.c
  src/text.c)
target_include_directories(staticpagegen_core PUBLIC src)

add_executable(staticpagegen src/main.c)
target_link_libraries(staticpagegen PRIVATE staticpagegen_core)

include(GNUInstallDirs)
install(TARGETS staticpagegen RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES man/staticpagegen.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)

include(CTest)
if(BUILD_TESTING)
  add_executable(unit tests/unit.c)
  target_link_libraries(unit PRIVATE staticpagegen_core)
  add_test(NAME unit COMMAND unit)

  find_package(Python3 3.8 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME program
      COMMAND Python3::Interpreter -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/run.py $<TARGET_FILE:staticpagegen>)
  else()
    message(STATUS "Python 3.8 or later was not found: the tests of the finished program are left out")
  endif()

  find_program(MANDOC mandoc)
  mark_as_advanced(MANDOC)
  if(MANDOC)
    add_test(NAME manual COMMAND ${MANDOC} -T lint -W style ${CMAKE_CURRENT_SOURCE_DIR}/man/staticpagegen.1)
  else()
    message(STATUS "mandoc was not found: the manual page is not checked")
  endif()
endif()
