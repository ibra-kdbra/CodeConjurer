cmake_minimum_required(VERSION 3.16...3.28)
project(chess-engine VERSION 2.0 LANGUAGES CXX)

option(CHESS_BUILD_GUI "Build chess_gui, if raylib is available" ON)
option(CHESS_FETCH_RAYLIB "Download and build raylib if it isn't installed" OFF)
option(CHESS_NATIVE "Optimise for the CPU of this machine (the programs may not run on others)" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# A chess engine compiled without optimisations is useless
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Threads REQUIRED)

# Everything but the interfaces, without any dependency
add_library(chess_engine STATIC
  src/bitboard.cpp
  src/board.cpp
  src/debug.cpp
  src/evaluate.cpp
  src/move_gen.cpp
  src/position.cpp
  src/search.cpp
  src/transposition.cpp
  src/uci.cpp
)
target_include_directories(chess_engine PUBLIC include)
target_link_libraries(chess_engine PUBLIC Threads::Threads)
target_compile_options(chess_engine PRIVATE -Wall -Wextra)
if (CHESS_NATIVE)
  target_compile_options(chess_engine PUBLIC -march=native)
endif()

# What is seen and heard of the board, without any dependency: only built if something needs it
add_library(chess_art STATIC EXCLUDE_FROM_ALL
  src/layout.cpp
  src/lettering.cpp
  src/piece_art.cpp
  src/shapes.cpp
  src/sounds.cpp
)
target_include_directories(chess_art PUBLIC include)
target_compile_options(chess_art PRIVATE -Wall -Wextra)

add_executable(chess_uci src/uci_main.cpp)
target_link_libraries(chess_uci PRIVATE chess_engine)
target_compile_options(chess_uci PRIVATE -Wall -Wextra)

add_executable(chess_perft src/perft.cpp)
target_link_libraries(chess_perft PRIVATE chess_engine)
target_compile_options(chess_perft PRIVATE -Wall -Wextra)

include(GNUInstallDirs)
install(TARGETS chess_uci chess_perft RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if (CHESS_BUILD_GUI)
  find_package(raylib QUIET)
  if (NOT raylib_FOUND AND CHESS_FETCH_RAYLIB)
    message(STATUS "raylib not found, downloading it")
    enable_language(C)
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    # Don't install the headers and the library of raylib with our programs
    set(raylib_install)
    if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
      set(raylib_install EXCLUDE_FROM_ALL)
    endif()
    FetchContent_Declare(
      raylib
      URL https://github.com/raysan5/raylib/archive/refs/tags/5.5.tar.gz
      URL_HASH SHA256=aea98ecf5bc5c5e0b789a76de0083a21a70457050ea4cc2aec7566935f5e258e
      ${raylib_install}
    )
    FetchContent_MakeAvailable(raylib)
  endif()

  if (TARGET raylib)
    add_executable(chess_gui src/gui_chess.cpp)
    target_link_libraries(chess_gui PRIVATE chess_engine chess_art raylib)
    target_compile_options(chess_gui PRIVATE -Wall -Wextra)
    install(TARGETS chess_gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  else()
    message(STATUS "raylib not found, chess_gui won't be built (install it, or use -DCHESS_FETCH_RAYLIB=ON)")
  endif()
endif()

include(CTest)
if (BUILD_TESTING)
  add_subdirectory(tests)
endif()
