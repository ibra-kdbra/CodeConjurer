cmake_minimum_required(VERSION 3.16...3.28)
project(verlet VERSION 1.0.0 LANGUAGES CXX DESCRIPTION "Falling and piling discs, computed by several threads")

option(VERLET_BUILD_VIEWER "Build verlet-view if SFML 2.6 is found" ON)
option(VERLET_FETCH_SFML "Download SFML 2.6.2 if it is not installed" OFF)
option(BUILD_SHARED_LIBS "Build shared libraries" OFF)
set(VERLET_SANITIZE "" CACHE STRING "Sanitizers for all targets, for example 'address,undefined' or 'thread'")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

if(VERLET_SANITIZE)
  add_compile_options(-fsanitize=${VERLET_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${VERLET_SANITIZE})
endif()

function(verlet_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  elseif(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  endif()
endfunction()

# --- Library ----------------------------------------------------------------------------------------------------------

add_library(verlet
  src/core/cell_grid.cpp
  src/core/scene.cpp
  src/core/task_pool.cpp
  src/core/world.cpp)
add_library(verlet::verlet ALIAS verlet)
target_include_directories(verlet PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(verlet PUBLIC cxx_std_17)
target_link_libraries(verlet PUBLIC Threads::Threads)
verlet_warnings(verlet)
# A compiler that joins a multiplication and an addition into one operation rounds once instead of twice. The results
# would then differ between processors and optimisation levels. The programs need the option, too, because they contain
# copies of the inline functions.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(verlet PUBLIC $<BUILD_INTERFACE:-ffp-contract=off>)
endif()

# --- Programs without a window ----------------------------------------------------------------------------------------

configure_file(src/apps/version.hpp.in generated/version.hpp @ONLY)
add_library(verlet_apps STATIC src/apps/arguments.cpp src/apps/output.cpp)
target_include_directories(verlet_apps PUBLIC src/apps ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(verlet_apps PUBLIC verlet)
verlet_warnings(verlet_apps)

add_executable(verlet-run src/apps/run.cpp)
add_executable(verlet-bench src/apps/bench.cpp)
foreach(program IN ITEMS verlet-run verlet-bench)
  target_link_libraries(${program} PRIVATE verlet_apps)
  verlet_warnings(${program})
endforeach()

# --- Viewer -----------------------------------------------------------------------------------------------------------

# The parts that need no SFML are always built and tested.
add_library(verlet_view_parts STATIC src/viewer/stroke_text.cpp)
target_include_directories(verlet_view_parts PUBLIC src/viewer)
target_link_libraries(verlet_view_parts PUBLIC verlet)
verlet_warnings(verlet_view_parts)

if(VERLET_BUILD_VIEWER)
  find_package(SFML 2.6 COMPONENTS graphics window system QUIET)
  if(NOT SFML_FOUND AND VERLET_FETCH_SFML)
    include(FetchContent)
    set(SFML_BUILD_AUDIO OFF CACHE BOOL "" FORCE)
    set(SFML_BUILD_NETWORK OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SFML
      URL https://github.com/SFML/SFML/archive/refs/tags/2.6.2.tar.gz
      URL_HASH SHA256=15ff4d608a018f287c6a885db0a2da86ea389e516d2323629e4d4407a7ce047f)
    FetchContent_MakeAvailable(SFML)
  endif()
  if(TARGET sfml-graphics)
    add_executable(verlet-view src/viewer/display_check.cpp src/viewer/view.cpp)
    target_link_libraries(verlet-view PRIVATE verlet_apps verlet_view_parts sfml-graphics sfml-window sfml-system)
    verlet_warnings(verlet-view)
    message(STATUS "verlet: building the viewer verlet-view")
  else()
    message(STATUS "verlet: SFML 2.6 not found (SFML 3 is not supported), skipping the viewer verlet-view")
  endif()
else()
  message(STATUS "verlet: viewer switched off")
endif()

# --- Installation -----------------------------------------------------------------------------------------------------

install(TARGETS verlet verlet-run verlet-bench EXPORT verletTargets
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(TARGET verlet-view)
  install(TARGETS verlet-view RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(DIRECTORY include/verlet DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT verletTargets NAMESPACE verlet:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/verlet)
write_basic_package_version_file(verletConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(FILES cmake/verletConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/verletConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/verlet)

# --- Tests ------------------------------------------------------------------------------------------------------------

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
