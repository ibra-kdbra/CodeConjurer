cmake_minimum_required(VERSION 3.16)
project(TrigonometricFunctions VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TRIG_WINDOW "Build the window (needs GLFW and OpenGL)" ON)
option(TRIG_PNG "Write PNG files (needs libpng)" ON)
set(TRIG_SANITIZE "" CACHE STRING "Sanitizers for GCC and Clang, for example address,undefined")

include(GNUInstallDirs)

add_library(trig_options INTERFACE)
if(MSVC)
  target_compile_options(trig_options INTERFACE /W4 /utf-8)
else()
  target_compile_options(trig_options INTERFACE -Wall -Wextra -Wshadow -Wconversion)
endif()
if(TRIG_SANITIZE)
  target_compile_options(trig_options INTERFACE -fsanitize=${TRIG_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
  target_link_options(trig_options INTERFACE -fsanitize=${TRIG_SANITIZE})
endif()

# Calculation, drawing in memory, files and the state of the window. Nothing in here needs a display.
add_library(trig STATIC
  lib/trig/curve.cpp
  lib/trig/drawing.cpp
  lib/trig/export.cpp
  lib/trig/files.cpp
  lib/trig/functions.cpp
  lib/trig/layout.cpp
  lib/trig/lettering.cpp
  lib/trig/marks.cpp
  lib/trig/picture.cpp
  lib/trig/raster.cpp
  lib/trig/session.cpp
  lib/trig/table.cpp
  lib/trig/text.cpp
  lib/trig/view.cpp)
target_include_directories(trig PUBLIC lib)
target_link_libraries(trig PRIVATE trig_options)

if(TRIG_PNG)
  find_package(PNG QUIET)
  if(PNG_FOUND)
    target_link_libraries(trig PRIVATE PNG::PNG)
    target_compile_definitions(trig PRIVATE TRIG_PNG)
  else()
    message(STATUS "TrigonometricFunctions: no PNG files, because libpng is missing (Debian and Ubuntu: libpng-dev). SVG and PPM work.")
  endif()
endif()

add_library(trig_app STATIC app/options.cpp)
target_include_directories(trig_app PUBLIC app)
target_link_libraries(trig_app PUBLIC trig PRIVATE trig_options)

add_executable(TrigonometricFunctions app/main.cpp)
target_compile_definitions(TrigonometricFunctions PRIVATE TRIG_VERSION="${PROJECT_VERSION}")
target_link_libraries(TrigonometricFunctions PRIVATE trig_app trig_options)

set(TRIG_HAS_WINDOW OFF)
if(TRIG_WINDOW)
  find_package(glfw3 3.3 QUIET)
  set(OpenGL_GL_PREFERENCE GLVND)
  find_package(OpenGL QUIET)
  if(glfw3_FOUND AND OPENGL_FOUND)
    set(TRIG_HAS_WINDOW ON)
    add_library(trig_window STATIC window/window.cpp)
    target_include_directories(trig_window PUBLIC window)
    target_link_libraries(trig_window PUBLIC trig glfw OpenGL::GL PRIVATE trig_options)
    target_link_libraries(TrigonometricFunctions PRIVATE trig_window)
    target_compile_definitions(TrigonometricFunctions PRIVATE TRIG_WINDOW)
  else()
    message(STATUS "TrigonometricFunctions: no window, because GLFW 3.3 or OpenGL is missing (Debian and Ubuntu: libglfw3-dev libgl-dev). "
                   "--render and --table are built and tested.")
  endif()
endif()

install(TARGETS TrigonometricFunctions RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(TRIG_HAS_WINDOW AND UNIX AND NOT APPLE)
  install(FILES data/TrigonometricFunctions.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES data/TrigonometricFunctions.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  include(CTest)
  if(BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()
