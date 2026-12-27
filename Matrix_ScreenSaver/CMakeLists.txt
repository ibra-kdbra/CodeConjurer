cmake_minimum_required(VERSION 3.16...3.28)
project(matrix LANGUAGES C)

if(NOT UNIX)
  message(FATAL_ERROR "matrix needs a system with POSIX terminals.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CTest)
include(GNUInstallDirs)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_compile_definitions(_XOPEN_SOURCE=700 _DEFAULT_SOURCE _DARWIN_C_SOURCE __BSD_VISIBLE=1)
add_compile_options(-Wall -Wextra)

# Everything but main(), so that tests can use the same parts.
add_library(matrix_parts STATIC
  src/arguments.c src/characters.c src/colour.c src/keys.c src/number.c src/options.c
  src/painter.c src/picture.c src/player.c src/program.c src/rain.c src/random.c
  src/terminal.c src/text.c)
target_include_directories(matrix_parts PUBLIC src)

add_executable(matrix src/main.c)
target_link_libraries(matrix PRIVATE matrix_parts)

install(TARGETS matrix RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES doc/matrix.6 DESTINATION ${CMAKE_INSTALL_MANDIR}/man6)

if(BUILD_TESTING)
  add_library(test_tools STATIC tests/check.c tests/compare.c tests/screen.c tests/session.c)
  target_link_libraries(test_tools PUBLIC matrix_parts)
  target_include_directories(test_tools PUBLIC tests)

  add_executable(unit tests/unit.c tests/unit_base.c tests/unit_rain.c)
  target_link_libraries(unit PRIVATE test_tools)
  add_test(NAME unit COMMAND unit)

  add_executable(program_tests
    tests/program_tests.c tests/program_print.c tests/program_terminal.c tests/forecast.c)
  target_link_libraries(program_tests PRIVATE test_tools)
  add_test(NAME program COMMAND program_tests $<TARGET_FILE:matrix>)

  add_test(NAME documents
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/documents.sh $<TARGET_FILE:matrix>)
  add_test(NAME install COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/install.sh)
endif()
