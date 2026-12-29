cmake_minimum_required(VERSION 3.16...4.0)
project(MarbleMarcher VERSION 1.0.0 DESCRIPTION "Roll a glass marble over a fractal to the flag" LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Kind of build" FORCE)
endif()

option(MARBLE_WINDOW "Build the game with its window (needs SDL2)" ON)
option(MARBLE_TOOLS "Build the tools that search for levels and write the sounds" OFF)
set(MARBLE_SANITIZE "" CACHE STRING "Sanitizers for GCC and Clang, for example address,undefined or thread")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(marble_flags INTERFACE)
# Products and sums must not be fused: a replay has to end the same way with every optimisation.
target_compile_options(marble_flags INTERFACE -Wall -Wextra -ffp-contract=off)
if(MARBLE_SANITIZE)
  target_compile_options(marble_flags INTERFACE -fsanitize=${MARBLE_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  target_link_options(marble_flags INTERFACE -fsanitize=${MARBLE_SANITIZE})
endif()

set(generated ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${generated})

# Puts text files into the program. `files` is a list with absolute paths.
function(marble_embed name files)
  string(REPLACE ";" "," joined "${files}")
  add_custom_command(
    OUTPUT ${generated}/${name}.cpp
    COMMAND ${CMAKE_COMMAND} -DOUTPUT=${generated}/${name}.cpp -DNAME=${name} "-DFILES=${joined}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${files} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Embedding ${name}"
    VERBATIM)
endfunction()

file(GLOB level_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/levels/*.level)
list(SORT level_files)
marble_embed(levelTexts "${level_files}")

find_package(Threads REQUIRED)

# Simulation, levels, records, replays, menus, sound and the processor's pictures: no window, no sound device.
add_library(marble_core STATIC
  src/core/all_levels.cpp
  src/core/audit.cpp
  src/core/camera.cpp
  src/core/commands.cpp
  src/core/controls.cpp
  src/core/course.cpp
  src/core/display.cpp
  src/core/level.cpp
  src/core/level_text.cpp
  src/core/lines.cpp
  src/core/marble.cpp
  src/core/menu.cpp
  src/core/options.cpp
  src/core/overlay.cpp
  src/core/replay.cpp
  src/core/run.cpp
  src/core/shape.cpp
  src/core/sound.cpp
  src/core/store.cpp
  src/core/surface.cpp
  src/core/tracer.cpp
  src/core/tricks.cpp
  src/core/turns.cpp
  ${generated}/levelTexts.cpp)
target_include_directories(marble_core PUBLIC src)
target_link_libraries(marble_core PUBLIC marble_flags Threads::Threads)

add_library(marble_tools STATIC tools/judge.cpp tools/pathfinder.cpp tools/picture_file.cpp)
target_include_directories(marble_tools PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(marble_tools PUBLIC marble_core)

add_executable(make_icon tools/make_icon.cpp)
target_link_libraries(make_icon PRIVATE marble_tools)

set(icon_png ${generated}/marblemarcher.png)
add_custom_command(
  OUTPUT ${icon_png} ${generated}/icon.cpp
  COMMAND make_icon ${icon_png} ${generated}/icon.cpp
  DEPENDS make_icon
  COMMENT "Drawing the icon"
  VERBATIM)
add_custom_target(marble_icon ALL DEPENDS ${icon_png})

add_executable(MarbleMarcher src/main.cpp)
target_link_libraries(MarbleMarcher PRIVATE marble_core)

if(MARBLE_WINDOW)
  find_package(SDL2 2.0.18 QUIET)
  if(SDL2_FOUND AND NOT TARGET SDL2::SDL2)
    set(SDL2_FOUND FALSE)  # an old package file without targets
  endif()
  if(NOT SDL2_FOUND)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(MARBLE_SDL2 QUIET IMPORTED_TARGET sdl2>=2.0.18)
    endif()
  endif()
  if(TARGET SDL2::SDL2 OR TARGET PkgConfig::MARBLE_SDL2)
    set(shared ${CMAKE_CURRENT_SOURCE_DIR}/src/shared)
    marble_embed(shaderTexts
      "${shared}/landscape_inputs.glsl;${shared}/landscape.glsl;${shared}/picture_inputs.glsl;${shared}/materials.glsl;${shared}/picture.glsl;${shared}/main.glsl;${shared}/probe.glsl")
    add_library(marble_window STATIC
      src/window/game.cpp
      src/window/gl.cpp
      src/window/painter.cpp
      src/window/speaker.cpp
      ${generated}/shaderTexts.cpp
      ${generated}/icon.cpp)
    target_link_libraries(marble_window PUBLIC marble_core)
    if(TARGET SDL2::SDL2)
      target_link_libraries(marble_window PUBLIC SDL2::SDL2)
    else()
      target_link_libraries(marble_window PUBLIC PkgConfig::MARBLE_SDL2)
    endif()
    target_link_libraries(MarbleMarcher PRIVATE marble_window)
    target_compile_definitions(MarbleMarcher PRIVATE MARBLE_WITH_WINDOW)
  else()
    message(WARNING "SDL2 2.0.18 or newer was not found: building MarbleMarcher without its window")
  endif()
endif()

if(MARBLE_TOOLS)
  add_executable(level_workshop tools/level_workshop.cpp)
  target_link_libraries(level_workshop PRIVATE marble_tools)
  add_executable(write_sounds tools/write_sounds.cpp)
  target_link_libraries(write_sounds PRIVATE marble_core)
endif()

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(TARGET marble_window)
  include(GNUInstallDirs)
  install(TARGETS MarbleMarcher RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES data/marblemarcher.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES ${icon_png} DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps)
endif()
