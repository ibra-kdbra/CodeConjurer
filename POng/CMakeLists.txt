cmake_minimum_required(VERSION 3.16...3.28)
project(POng VERSION 1.0.0 DESCRIPTION "Table tennis for one or two players" LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Type of build" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PONG_WINDOW "Build the window with SDL 2 if it is installed" ON)

include(CTest)
include(GNUInstallDirs)

function(pong_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

# Everything that can be decided without a window. It needs nothing but the standard library.
add_library(pong_core STATIC
  src/ball.cpp
  src/game.cpp
  src/match.cpp
  src/options.cpp
  src/pixel_letters.cpp
  src/robot.cpp
  src/scene.cpp
  src/simulation.cpp
  src/tones.cpp
  src/view.cpp)
target_include_directories(pong_core PUBLIC src)
pong_warnings(pong_core)

set(PONG_HAS_WINDOW OFF)
if(PONG_WINDOW)
  # Without a version, because SDL 2.0.10 to 2.0.12 do not tell CMake which one they are; src/sdl_app.cpp checks it.
  find_package(SDL2 CONFIG QUIET)
  if(SDL2_LIBRARIES AND NOT TARGET SDL2::SDL2)
    # SDL 2.0.10 only sets variables.
    separate_arguments(PONG_SDL_LIBRARIES UNIX_COMMAND "${SDL2_LIBRARIES}")
    add_library(SDL2::SDL2 INTERFACE IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES
      INTERFACE_INCLUDE_DIRECTORIES "${SDL2_INCLUDE_DIRS}"
      INTERFACE_LINK_LIBRARIES "${PONG_SDL_LIBRARIES}")
  endif()
  if(TARGET SDL2::SDL2)
    set(PONG_HAS_WINDOW ON)
    message(STATUS "POng: SDL 2 found (${SDL2_DIR}), the window is built")
  else()
    message(STATUS "POng: SDL 2 not found (Debian, Ubuntu: libsdl2-dev); only --simulate will work")
  endif()
else()
  message(STATUS "POng: PONG_WINDOW is off; only --simulate will work")
endif()

if(PONG_HAS_WINDOW)
  find_package(Threads REQUIRED)
  add_library(pong_window STATIC src/sdl_app.cpp)
  target_compile_definitions(pong_window PUBLIC SDL_MAIN_HANDLED)
  target_link_libraries(pong_window PUBLIC pong_core SDL2::SDL2 Threads::Threads)
else()
  add_library(pong_window STATIC src/window_none.cpp)
  target_link_libraries(pong_window PUBLIC pong_core)
endif()
pong_warnings(pong_window)

add_executable(pong src/main.cpp)
target_link_libraries(pong PRIVATE pong_window)
target_compile_definitions(pong PRIVATE PONG_VERSION="${PROJECT_VERSION}")
pong_warnings(pong)

install(TARGETS pong RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
