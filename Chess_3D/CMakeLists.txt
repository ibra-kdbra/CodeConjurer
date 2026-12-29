cmake_minimum_required(VERSION 3.16)
project(Chess_3D VERSION 1.0.0 LANGUAGES CXX)

# As a part of another project only the library "chess3d" is made.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(CHESS3D_ALONE ON)
else()
  set(CHESS3D_ALONE OFF)
endif()

if(CHESS3D_ALONE AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CHESS3D_WINDOW "Build the window (needs GLFW and the OpenGL headers)" ON)
set(CHESS3D_SANITIZE "" CACHE STRING "Sanitizers for GCC and Clang, for example address,undefined")

include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(chess3d_options INTERFACE)
if(MSVC)
  target_compile_options(chess3d_options INTERFACE /W4 /utf-8)
else()
  target_compile_options(chess3d_options INTERFACE -Wall -Wextra -Wshadow -Wconversion)
endif()
if(CHESS3D_SANITIZE)
  target_compile_options(chess3d_options INTERFACE -fsanitize=${CHESS3D_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
  target_link_options(chess3d_options INTERFACE -fsanitize=${CHESS3D_SANITIZE})
endif()

# Rules, notation, search, geometry and the state of a game. No display code in here.
add_library(chess3d STATIC
  lib/chess3d/base/files.cpp
  lib/chess3d/base/image.cpp
  lib/chess3d/base/numbers.cpp
  lib/chess3d/engine/evaluate.cpp
  lib/chess3d/engine/search.cpp
  lib/chess3d/engine/thinker.cpp
  lib/chess3d/play/picture.cpp
  lib/chess3d/play/session.cpp
  lib/chess3d/play/storage.cpp
  lib/chess3d/rules/bits.cpp
  lib/chess3d/rules/game.cpp
  lib/chess3d/rules/notation.cpp
  lib/chess3d/rules/pgn.cpp
  lib/chess3d/rules/position.cpp
  lib/chess3d/scene/camera.cpp
  lib/chess3d/scene/layout.cpp
  lib/chess3d/scene/lettering.cpp
  lib/chess3d/scene/picking.cpp
  lib/chess3d/scene/shapes.cpp)
target_include_directories(chess3d PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_compile_features(chess3d PUBLIC cxx_std_17)
if(CHESS3D_SANITIZE)
  target_link_options(chess3d PUBLIC -fsanitize=${CHESS3D_SANITIZE})
endif()
target_link_libraries(chess3d PUBLIC Threads::Threads PRIVATE $<BUILD_INTERFACE:chess3d_options>)

if(NOT CHESS3D_ALONE)
  return()
endif()

set(CHESS3D_HAS_WINDOW OFF)
if(CHESS3D_WINDOW)
  find_package(glfw3 3.3 QUIET)
  find_path(CHESS3D_GL_HEADERS GL/glcorearb.h)
  if(glfw3_FOUND AND CHESS3D_GL_HEADERS)
    set(CHESS3D_HAS_WINDOW ON)
  else()
    message(STATUS "chess-3d: no window, because GLFW 3.3 or GL/glcorearb.h is missing (Debian and Ubuntu: libglfw3-dev libgl-dev). "
                   "The library, the --headless commands and their tests are built.")
  endif()
endif()

add_executable(chess-3d app/commands.cpp app/main.cpp app/options.cpp app/selftest.cpp)
target_compile_definitions(chess-3d PRIVATE CHESS3D_VERSION="${PROJECT_VERSION}")
target_link_libraries(chess-3d PRIVATE chess3d chess3d_options)

if(CHESS3D_HAS_WINDOW)
  add_library(chess3d_window STATIC window/gl.cpp window/renderer.cpp window/window.cpp)
  target_include_directories(chess3d_window PUBLIC window)
  target_include_directories(chess3d_window SYSTEM PUBLIC ${CHESS3D_GL_HEADERS})
  target_link_libraries(chess3d_window PUBLIC chess3d glfw PRIVATE chess3d_options)
  target_link_libraries(chess-3d PRIVATE chess3d_window)
  target_compile_definitions(chess-3d PRIVATE CHESS3D_WINDOW)
endif()

install(TARGETS chess-3d RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
  install(FILES data/chess-3d.6 DESTINATION ${CMAKE_INSTALL_MANDIR}/man6)
  if(CHESS3D_HAS_WINDOW)
    # The program draws its own icon.
    if(NOT CMAKE_CROSSCOMPILING)
      set(CHESS3D_ICON ${CMAKE_CURRENT_BINARY_DIR}/chess-3d.svg)
      add_custom_command(OUTPUT ${CHESS3D_ICON} COMMAND chess-3d --headless icon ${CHESS3D_ICON} DEPENDS chess-3d VERBATIM)
      add_custom_target(chess3d_icon ALL DEPENDS ${CHESS3D_ICON})
      install(FILES ${CHESS3D_ICON} DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    endif()
    install(FILES data/chess-3d.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
