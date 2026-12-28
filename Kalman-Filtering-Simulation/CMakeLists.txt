cmake_minimum_required(VERSION 3.16...3.28)
project(kfs VERSION 1.0.0 LANGUAGES CXX DESCRIPTION "Simulation of a vehicle, its sensors and three Kalman filters")

option(KFS_BUILD_VIEWER "Build kfview if SDL2 is found" ON)
set(KFS_SANITIZE "" CACHE STRING "Sanitizers for all targets, for example 'address,undefined'")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Eigen3 3.3 NO_MODULE QUIET)
if(NOT TARGET Eigen3::Eigen)
  message(FATAL_ERROR "kfs: Eigen 3 is missing. On Debian or Ubuntu: sudo apt install libeigen3-dev. "
                      "Elsewhere set Eigen3_DIR to the folder with Eigen3Config.cmake.")
endif()

if(KFS_SANITIZE)
  add_compile_options(-fsanitize=${KFS_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${KFS_SANITIZE})
endif()

function(kfs_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  elseif(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  endif()
endfunction()

# --- Library ----------------------------------------------------------------------------------------------------------

add_library(kfs
  src/core/builtin_scenarios.cpp
  src/core/driver.cpp
  src/core/filter.cpp
  src/core/fix_history.cpp
  src/core/linear_filter.cpp
  src/core/motion_model.cpp
  src/core/pose_filter.cpp
  src/core/random.cpp
  src/core/scenario.cpp
  src/core/sensors.cpp
  src/core/simulation.cpp
  src/core/start_finder.cpp
  src/core/statistics.cpp
  src/core/vehicle.cpp)
add_library(kfs::kfs ALIAS kfs)
target_include_directories(kfs PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(kfs PUBLIC cxx_std_17)
target_link_libraries(kfs PUBLIC Eigen3::Eigen)
kfs_warnings(kfs)

# --- Command line -----------------------------------------------------------------------------------------------------

configure_file(src/apps/version.hpp.in generated/version.hpp @ONLY)
add_library(kfs_apps STATIC src/apps/arguments.cpp src/apps/output.cpp)
target_include_directories(kfs_apps PUBLIC src/apps ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(kfs_apps PUBLIC kfs)
kfs_warnings(kfs_apps)

add_executable(kfsim src/apps/kfsim.cpp)
target_link_libraries(kfsim PRIVATE kfs_apps)
kfs_warnings(kfsim)

# --- Viewer -----------------------------------------------------------------------------------------------------------

# The parts that need no SDL are always built and tested.
add_library(kfs_view_parts STATIC
  src/viewer/keyboard.cpp
  src/viewer/painting.cpp
  src/viewer/session.cpp
  src/viewer/stroke_font.cpp)
target_include_directories(kfs_view_parts PUBLIC src/viewer)
target_link_libraries(kfs_view_parts PUBLIC kfs_apps)
kfs_warnings(kfs_view_parts)

if(KFS_BUILD_VIEWER)
  find_package(SDL2 2.0.18 CONFIG QUIET)  # the first version with SDL_RenderGeometry
  if(TARGET SDL2::SDL2)
    add_executable(kfview src/viewer/kfview.cpp)
    target_link_libraries(kfview PRIVATE kfs_view_parts SDL2::SDL2 $<TARGET_NAME_IF_EXISTS:SDL2::SDL2main>)
    kfs_warnings(kfview)
    message(STATUS "kfs: building the viewer kfview")
  else()
    message(STATUS "kfs: SDL2 2.0.18 or later not found, skipping the viewer kfview")
  endif()
else()
  message(STATUS "kfs: viewer switched off")
endif()

# --- Installation -----------------------------------------------------------------------------------------------------

install(TARGETS kfs kfsim EXPORT kfsTargets
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(TARGET kfview)
  install(TARGETS kfview RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(DIRECTORY include/kfs DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT kfsTargets NAMESPACE kfs:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/kfs)
write_basic_package_version_file(kfsConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(FILES cmake/kfsConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/kfsConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/kfs)

# --- Tests ------------------------------------------------------------------------------------------------------------

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
