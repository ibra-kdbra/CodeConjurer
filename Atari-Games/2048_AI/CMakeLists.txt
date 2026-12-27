cmake_minimum_required(VERSION 3.16...3.28)
project(ai2048 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(AI2048_PYTHON "Build the Python module, if the headers of Python and pybind11 are installed" ON)

include(CTest)
include(GNUInstallDirs)
find_package(Threads REQUIRED)

if(MSVC)
  set(ai2048_warnings /W4)
else()
  set(ai2048_warnings -Wall -Wextra)
endif()

# Without this, compilers for ARM join a multiplication and an addition into one step with another rounding. Then moves
# with nearly the same value are chosen differently, and the same seed gives other games than on x86.
set(ai2048_same_rounding $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-ffp-contract=off>)

add_library(ai2048_core STATIC
  src/arguments.cpp src/board.cpp src/commands.cpp src/commands_learn.cpp src/commands_measure.cpp
  src/commands_play.cpp src/console.cpp src/files.cpp src/human_game.cpp src/interrupt.cpp src/network.cpp
  src/numbers.cpp src/player.cpp src/player_text.cpp src/rating.cpp src/record.cpp src/results.cpp src/search.cpp
  src/tournament.cpp)
target_include_directories(ai2048_core PUBLIC src)
target_compile_features(ai2048_core PUBLIC cxx_std_17)
target_compile_options(ai2048_core PRIVATE ${ai2048_warnings} PUBLIC ${ai2048_same_rounding})
target_link_libraries(ai2048_core PUBLIC Threads::Threads)

add_executable(ai2048 src/main.cpp)
target_link_libraries(ai2048 PRIVATE ai2048_core)
target_compile_options(ai2048 PRIVATE ${ai2048_warnings})
install(TARGETS ai2048 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# The Python module. The normal build does not need it.
if(AI2048_PYTHON)
  if(CMAKE_VERSION VERSION_LESS 3.18)
    find_package(Python3 COMPONENTS Interpreter Development QUIET)
  else()
    find_package(Python3 COMPONENTS Interpreter Development.Module QUIET)
  endif()
  if(Python3_FOUND)
    set(PYBIND11_FINDPYTHON OFF)
    set(PYTHON_EXECUTABLE ${Python3_EXECUTABLE})
    find_package(pybind11 2.11 CONFIG QUIET)
  endif()
  if(Python3_FOUND AND pybind11_FOUND)
    pybind11_add_module(players MODULE python/module.cpp
      src/board.cpp src/files.cpp src/network.cpp src/numbers.cpp src/player.cpp src/player_text.cpp src/rating.cpp
      src/search.cpp)
    target_include_directories(players PRIVATE src)
    target_compile_features(players PRIVATE cxx_std_17)
    target_compile_options(players PRIVATE ${ai2048_warnings} ${ai2048_same_rounding})
  else()
    message(STATUS "ai2048: the Python module is left out, it needs the headers of Python and pybind11 "
                   "(on Ubuntu and Debian python3-dev and pybind11-dev)")
  endif()
endif()

if(BUILD_TESTING)
  find_package(GTest QUIET)
  if(GTest_FOUND OR GTEST_FOUND)
    set(ai2048_gtest GTest::gtest GTest::gtest_main)
    if(NOT TARGET GTest::gtest)
      set(ai2048_gtest GTest::GTest GTest::Main) # the names that CMake gives them before 3.20
    endif()
    add_executable(ai2048_tests
      tests/board_test.cpp tests/files_test.cpp tests/network_test.cpp tests/player_test.cpp tests/tournament_test.cpp)
    target_link_libraries(ai2048_tests PRIVATE ai2048_core ${ai2048_gtest})
    target_compile_options(ai2048_tests PRIVATE ${ai2048_warnings})
    add_test(NAME ai2048_core COMMAND ai2048_tests)
    if(UNIX)
      add_executable(ai2048_terminal_test tests/terminal_test.cpp)
      target_compile_features(ai2048_terminal_test PRIVATE cxx_std_17)
      target_link_libraries(ai2048_terminal_test PRIVATE ${ai2048_gtest})
      target_compile_options(ai2048_terminal_test PRIVATE ${ai2048_warnings})
      add_test(NAME ai2048_terminal COMMAND ai2048_terminal_test $<TARGET_FILE:ai2048>)
      set_tests_properties(ai2048_terminal PROPERTIES TIMEOUT 120)
    endif()
  else()
    message(STATUS "ai2048: GoogleTest was not found, so most tests are left out. "
                   "On Ubuntu and Debian install libgtest-dev.")
  endif()
  add_test(NAME ai2048_program
    COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:ai2048> -DPART=${CMAKE_CURRENT_BINARY_DIR}
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/program_test -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/program_test.cmake)

  if(TARGET players)
    foreach(part players browser)
      add_test(NAME ai2048_python_${part}
        COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_${part}.py)
      set_tests_properties(ai2048_python_${part} PROPERTIES
        ENVIRONMENT "PYTHONPATH=$<TARGET_FILE_DIR:players>;PYTHONDONTWRITEBYTECODE=1")
    endforeach()
  endif()
endif()
