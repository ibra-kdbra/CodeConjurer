# Builds the three programs together. Each directory can also be configured alone.
cmake_minimum_required(VERSION 3.16...3.28)
project(atari_games LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CTest)

if(UNIX)
  add_subdirectory(Tetris)
else()
  message(STATUS "tetris is left out: it needs a system with POSIX terminals")
endif()
add_subdirectory(Snake)
add_subdirectory(2048_AI)
