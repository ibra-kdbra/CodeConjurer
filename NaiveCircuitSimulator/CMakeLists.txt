cmake_minimum_required(VERSION 3.16...3.28)
project(nodewise VERSION 1.0.0 DESCRIPTION "Electric circuit simulator" LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(NODEWISE_BUILD_EDITOR "Build the graphical editor if SDL2 is available" ON)
option(NODEWISE_BUILD_BENCHMARK "Build the program nodewise-bench" ON)
set(NODEWISE_SANITIZE "" CACHE STRING "Value for -fsanitize=, for example address,undefined or thread")
if(NOT NODEWISE_SANITIZE AND CMAKE_CXX_FLAGS MATCHES "-fsanitize=([^ ]+)")
  set(NODEWISE_SANITIZE "${CMAKE_MATCH_1}")  # chosen with the general flags of the compiler
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CheckCXXSourceCompiles)
check_cxx_source_compiles("
  #include <charconv>
  int main() { double x = 0; const char* t = \"1\"; std::from_chars(t, t + 1, x); char b[9]; std::to_chars(b, b + 9, x); }"
  NODEWISE_HAS_FLOAT_CHARCONV)
if(NOT NODEWISE_HAS_FLOAT_CHARCONV)
  message(FATAL_ERROR "nodewise needs std::from_chars for floating point numbers: use the library of GCC 11 or newer")
endif()

include(GNUInstallDirs)

if(NODEWISE_SANITIZE)
  add_compile_options(-fsanitize=${NODEWISE_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=${NODEWISE_SANITIZE})
endif()

configure_file(include/nodewise/version.hpp.in generated/nodewise/version.hpp @ONLY)

# ---- library ------------------------------------------------------------------------------------------------------

add_library(nodewise
  src/ac_sweep.cpp
  src/circuit.cpp
  src/dc_sweep.cpp
  src/message_list.cpp
  src/netlist_read.cpp
  src/netlist_write.cpp
  src/network.cpp
  src/operating_point.cpp
  src/quantity.cpp
  src/results.cpp
  src/rules.cpp
  src/solver.cpp
  src/sparse_lu.cpp
  src/statements.cpp
  src/structure.cpp
  src/text.cpp
  src/transient.cpp
  src/waveform.cpp)
add_library(nodewise::nodewise ALIAS nodewise)
target_compile_features(nodewise PUBLIC cxx_std_17)
# src/wide.hpp needs every operation rounded as written.
target_compile_options(nodewise PRIVATE -Wall -Wextra -ffp-contract=off)
target_include_directories(nodewise PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

# ---- command line program -----------------------------------------------------------------------------------------

add_executable(nodewise-program app/files.cpp app/main.cpp app/options.cpp app/report.cpp)
set_target_properties(nodewise-program PROPERTIES OUTPUT_NAME nodewise)
target_compile_options(nodewise-program PRIVATE -Wall -Wextra)
target_link_libraries(nodewise-program PRIVATE nodewise)

# ---- editor -------------------------------------------------------------------------------------------------------

# All of its logic and drawing; the tests use it without a window. Built only for one of these two.
add_library(nodewise-editor-core STATIC EXCLUDE_FROM_ALL editor/canvas.cpp editor/paint.cpp editor/session.cpp editor/sheet.cpp)
target_compile_options(nodewise-editor-core PRIVATE -Wall -Wextra)
target_include_directories(nodewise-editor-core PUBLIC editor)
target_link_libraries(nodewise-editor-core PUBLIC nodewise)

set(build_editor OFF)
if(NODEWISE_BUILD_EDITOR)
  find_package(SDL2 QUIET)
  if(TARGET SDL2::SDL2)
    set(build_editor ON)
  else()
    message(STATUS "SDL2 is not installed, or too old: nodewise-editor is left out")
  endif()
else()
  message(STATUS "NODEWISE_BUILD_EDITOR is off: nodewise-editor is left out")
endif()
if(build_editor)
  add_executable(nodewise-editor app/files.cpp editor/main.cpp)
  target_compile_options(nodewise-editor PRIVATE -Wall -Wextra)
  target_link_libraries(nodewise-editor PRIVATE nodewise-editor-core SDL2::SDL2)
  install(TARGETS nodewise-editor RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(NODEWISE_BUILD_BENCHMARK)
  add_executable(nodewise-bench bench/bench.cpp)
  target_compile_options(nodewise-bench PRIVATE -Wall -Wextra)
  target_link_libraries(nodewise-bench PRIVATE nodewise)
endif()

# ---- installation -------------------------------------------------------------------------------------------------

install(TARGETS nodewise EXPORT nodewiseTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS nodewise-program RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/nodewise ${CMAKE_CURRENT_BINARY_DIR}/generated/nodewise
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} FILES_MATCHING PATTERN "*.hpp")

include(CMakePackageConfigHelpers)
set(package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/nodewise)
configure_package_config_file(cmake/nodewiseConfig.cmake.in nodewiseConfig.cmake INSTALL_DESTINATION ${package_dir})
write_basic_package_version_file(nodewiseConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(EXPORT nodewiseTargets NAMESPACE nodewise:: DESTINATION ${package_dir})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/nodewiseConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/nodewiseConfigVersion.cmake
  DESTINATION ${package_dir})

# ---- tests --------------------------------------------------------------------------------------------------------

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
