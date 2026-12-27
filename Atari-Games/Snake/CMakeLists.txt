cmake_minimum_required(VERSION 3.16...3.28)
project(snake LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SNAKE_WINDOW "Build the window with SFML; without it only --simulate and the rules are built" ON)
option(SNAKE_SOUND "Use the audio part of SFML as well" ON)

include(CTest)
include(GNUInstallDirs)

if(MSVC)
  set(snake_warnings /W4)
else()
  set(snake_warnings -Wall -Wextra)
endif()

# Everything that needs neither a window nor SFML.
add_library(snake_core STATIC
  src/drawing.cpp src/interface.cpp src/keeper.cpp src/leaderboard.cpp src/options.cpp src/rules.cpp
  src/safe_file.cpp src/settings.cpp src/simulate.cpp src/tones.cpp)
target_include_directories(snake_core PUBLIC src)
target_compile_features(snake_core PUBLIC cxx_std_17)
target_compile_options(snake_core PRIVATE ${snake_warnings})

set(snake_sfml_parts "")
if(SNAKE_WINDOW AND SNAKE_SOUND)
  find_package(SFML 2.5 COMPONENTS graphics window system audio CONFIG QUIET)
  if(SFML_FOUND)
    set(snake_sfml_parts sfml-graphics sfml-window sfml-system sfml-audio)
  endif()
endif()
if(SNAKE_WINDOW AND NOT snake_sfml_parts)
  find_package(SFML 2.5 COMPONENTS graphics window system CONFIG QUIET)
  if(SFML_FOUND)
    set(snake_sfml_parts sfml-graphics sfml-window sfml-system)
    message(STATUS "snake: built without sound")
  endif()
endif()

add_executable(snake src/main.cpp)
target_link_libraries(snake PRIVATE snake_core)
target_compile_options(snake PRIVATE ${snake_warnings})
if(snake_sfml_parts)
  target_sources(snake PRIVATE src/window_sfml.cpp)
  target_link_libraries(snake PRIVATE ${snake_sfml_parts} ${CMAKE_DL_LIBS})
  if("sfml-audio" IN_LIST snake_sfml_parts)
    target_compile_definitions(snake PRIVATE SNAKE_WITH_SOUND)
  endif()
else()
  target_sources(snake PRIVATE src/window_none.cpp)
  if(SNAKE_WINDOW)
    message(STATUS "snake: SFML 2.5 or newer was not found, so the window is left out. "
                   "On Ubuntu and Debian install libsfml-dev and configure again.")
  else()
    message(STATUS "snake: the window is left out, as asked for by SNAKE_WINDOW=OFF")
  endif()
endif()

install(TARGETS snake RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
  find_package(GTest QUIET)
  if(GTest_FOUND OR GTEST_FOUND)
    set(snake_gtest GTest::gtest GTest::gtest_main)
    if(NOT TARGET GTest::gtest)
      set(snake_gtest GTest::GTest GTest::Main) # the names that CMake gives them before 3.20
    endif()
    add_executable(snake_tests
      tests/files_test.cpp tests/interface_test.cpp tests/options_test.cpp tests/rules_test.cpp)
    target_link_libraries(snake_tests PRIVATE snake_core ${snake_gtest})
    target_compile_options(snake_tests PRIVATE ${snake_warnings})
    add_test(NAME snake_core COMMAND snake_tests)
  else()
    message(STATUS "snake: GoogleTest was not found, so most tests are left out. "
                   "On Ubuntu and Debian install libgtest-dev.")
  endif()

  add_test(NAME snake_program
    COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:snake> -DBUILD=${CMAKE_BINARY_DIR} -DPART=${CMAKE_CURRENT_BINARY_DIR}
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/program_test -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/program_test.cmake)

  # The window itself is tested on a virtual display of its own.
  if(snake_sfml_parts AND UNIX AND NOT APPLE)
    find_package(X11 QUIET)
    find_program(SNAKE_XVFB Xvfb)
    if(X11_FOUND AND SNAKE_XVFB)
      add_executable(snake_window_test tests/window_test.cpp)
      target_include_directories(snake_window_test PRIVATE ${X11_INCLUDE_DIR})
      target_link_libraries(snake_window_test PRIVATE snake_core ${X11_LIBRARIES})
      target_compile_options(snake_window_test PRIVATE ${snake_warnings})
      add_test(NAME snake_window COMMAND snake_window_test $<TARGET_FILE:snake> ${SNAKE_XVFB})
      set_tests_properties(snake_window PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    else()
      message(STATUS "snake: the test of the window is left out, it needs Xvfb and the headers of X11 "
                     "(packages xvfb and libx11-dev).")
    endif()
  endif()
endif()
