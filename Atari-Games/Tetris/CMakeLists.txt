cmake_minimum_required(VERSION 3.16...3.28)
project(tetris LANGUAGES C)

if(NOT UNIX)
  message(FATAL_ERROR "tetris needs a system with POSIX terminals.")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CTest)
include(GNUInstallDirs)

# Everything but main(), so that the tests use the same parts.
add_library(tetris_parts STATIC
  src/keys.c src/options.c src/picture.c src/play.c src/results.c src/rules.c src/screen.c src/terminal.c)
target_include_directories(tetris_parts PUBLIC src)
target_compile_features(tetris_parts PUBLIC c_std_11)
target_compile_definitions(tetris_parts PUBLIC _XOPEN_SOURCE=700 _DEFAULT_SOURCE)
target_compile_options(tetris_parts PUBLIC -Wall -Wextra)

add_executable(tetris src/main.c)
target_link_libraries(tetris PRIVATE tetris_parts)

install(TARGETS tetris RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES doc/tetris.6 DESTINATION ${CMAKE_INSTALL_MANDIR}/man6)

if(BUILD_TESTING)
  add_library(tetris_test_tools STATIC tests/check.c tests/session.c)
  target_link_libraries(tetris_test_tools PUBLIC tetris_parts)
  target_include_directories(tetris_test_tools PUBLIC tests)

  foreach(name rules keys picture results program terminal)
    add_executable(tetris_${name}_test tests/${name}_test.c)
    target_link_libraries(tetris_${name}_test PRIVATE tetris_test_tools)
    add_test(NAME tetris_${name} COMMAND tetris_${name}_test $<TARGET_FILE:tetris>)
    set_tests_properties(tetris_${name} PROPERTIES TIMEOUT 120)
  endforeach()

  find_program(MAKE_PROGRAM_FOR_TEST NAMES gmake make)
  if(MAKE_PROGRAM_FOR_TEST)
    add_test(NAME tetris_install
      COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/install_test.sh
              ${MAKE_PROGRAM_FOR_TEST} ${CMAKE_CURRENT_SOURCE_DIR})
  endif()
endif()
