cmake_minimum_required(VERSION 3.16...4.0)
project(simplesdl2_game_template VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

option(GAME_WITH_WINDOW "Build the window and the pictures (needs SDL2)" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include(GNUInstallDirs)
include(CTest)

add_library(warnings INTERFACE)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(warnings INTERFACE -Wall -Wextra -Wshadow)
endif()

# --- The simulation: no window, no input, only the standard library ---
add_library(muster STATIC
  sim/regions.cpp sim/layer.cpp sim/search.cpp sim/places.cpp sim/ground.cpp sim/world.cpp
  sim/text.cpp sim/map.cpp)
target_include_directories(muster
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE sim)
target_compile_features(muster PUBLIC cxx_std_20)
target_link_libraries(muster PRIVATE $<BUILD_INTERFACE:warnings>)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  # Contracted operations round differently: the same orders must give the same result on every computer.
  target_compile_options(muster PRIVATE -ffp-contract=off)
endif()

# --- What the user does: inputs and scripts become orders ---
add_library(control STATIC control/camera.cpp control/commander.cpp control/script.cpp)
target_include_directories(control PUBLIC control)
target_link_libraries(control PUBLIC muster PRIVATE warnings)

# --- The picture and the window ---
set(HAVE_WINDOW OFF)
if(GAME_WITH_WINDOW)
  find_package(SDL2 QUIET)
  if(SDL2_FOUND)
    set(HAVE_WINDOW ON)
    message(STATUS "SDL2 ${SDL2_VERSION} found: the window and the pictures are built")
  else()
    message(WARNING "SDL2 was not found: the simulation, scripts without `picture` and their tests are built, but no window")
  endif()
else()
  message(STATUS "Built without a window and without pictures (GAME_WITH_WINDOW is off)")
endif()
add_library(view STATIC view/strokes.cpp)
target_include_directories(view PUBLIC view)
target_link_libraries(view PUBLIC control PRIVATE warnings)
if(HAVE_WINDOW)
  target_sources(view PRIVATE view/brush.cpp view/painter.cpp view/window.cpp)
  if(TARGET SDL2::SDL2)
    target_link_libraries(view PUBLIC SDL2::SDL2)
  else()
    target_include_directories(view SYSTEM PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(view PUBLIC ${SDL2_LIBRARIES})
  endif()
endif()

# --- The program ---
add_library(app STATIC app/options.cpp app/program.cpp)
target_include_directories(app PUBLIC app)
target_link_libraries(app PUBLIC view PRIVATE warnings)
target_compile_definitions(app PRIVATE GAME_VERSION="${PROJECT_VERSION}" $<$<BOOL:${HAVE_WINDOW}>:GAME_HAS_WINDOW>)

add_executable(game app/main.cpp)
target_link_libraries(game PRIVATE app warnings)

if(HAVE_WINDOW)
  add_executable(scout examples/scout.cpp)
  target_link_libraries(scout PRIVATE app warnings)
endif()

# --- The example maps ---
set(MAPS_DIR ${CMAKE_CURRENT_BINARY_DIR}/maps)
set(MAPS ${MAPS_DIR}/gate.map ${MAPS_DIR}/labyrinth.map ${MAPS_DIR}/columns.map)
add_custom_command(OUTPUT ${MAPS}
  COMMAND ${CMAKE_COMMAND} -DOUT=${MAPS_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/make_maps.cmake
  DEPENDS tools/make_maps.cmake
  COMMENT "Writing the example maps")
add_custom_target(maps ALL DEPENDS ${MAPS})

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

# --- Installation ---
install(TARGETS game RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS muster EXPORT muster ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(EXPORT muster NAMESPACE muster:: FILE musterConfig.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/muster)
install(DIRECTORY include/muster DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ${MAPS} DESTINATION ${CMAKE_INSTALL_DATADIR}/simplesdl2_game_template/maps)
