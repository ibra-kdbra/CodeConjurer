cmake_minimum_required(VERSION 3.16...3.28)
project(hailstone VERSION 1.0.0 DESCRIPTION "Collatz sequence explorer" LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(HAILSTONE_BUILD_BENCHMARK "Build the program hailstone-bench" ON)
set(HAILSTONE_SANITIZE "" CACHE STRING "Value for -fsanitize=, for example address,undefined or thread")
if(NOT HAILSTONE_SANITIZE AND CMAKE_CXX_FLAGS MATCHES "-fsanitize=([^ ]+)")
  set(HAILSTONE_SANITIZE "${CMAKE_MATCH_1}")  # chosen with the general flags of the compiler
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CheckCXXSourceCompiles)
check_cxx_source_compiles("
  __extension__ typedef unsigned __int128 wide;
  int main() { return static_cast<int>(static_cast<wide>(__builtin_clzll(1)) >> 64); }" HAILSTONE_HAS_INT128)
if(NOT HAILSTONE_HAS_INT128)
  message(FATAL_ERROR "hailstone needs 128-bit integers: use GCC or Clang on a 64-bit system")
endif()

include(GNUInstallDirs)
find_package(Threads REQUIRED)

if(HAILSTONE_SANITIZE)
  add_compile_options(-fsanitize=${HAILSTONE_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=${HAILSTONE_SANITIZE})
endif()

configure_file(include/hailstone/version.hpp.in generated/hailstone/version.hpp @ONLY)

add_library(hailstone
  src/decimal_value.cpp
  src/natural.cpp
  src/number_text.cpp
  src/random_start.cpp
  src/scan.cpp
  src/scan_tables.cpp
  src/trajectory.cpp)
add_library(hailstone::hailstone ALIAS hailstone)
target_compile_features(hailstone PUBLIC cxx_std_17)
target_compile_options(hailstone PRIVATE -Wall -Wextra)
target_include_directories(hailstone PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(hailstone PUBLIC Threads::Threads)

add_executable(hailstone-program app/commands.cpp app/main.cpp app/options.cpp app/output.cpp app/stop.cpp)
set_target_properties(hailstone-program PROPERTIES OUTPUT_NAME hailstone)
target_compile_options(hailstone-program PRIVATE -Wall -Wextra)
target_link_libraries(hailstone-program PRIVATE hailstone)

if(HAILSTONE_BUILD_BENCHMARK)
  add_executable(hailstone-bench bench/bench.cpp)
  target_compile_options(hailstone-bench PRIVATE -Wall -Wextra)
  target_compile_definitions(hailstone-bench PRIVATE HAILSTONE_BUILD_TYPE="$<CONFIG>")
  target_link_libraries(hailstone-bench PRIVATE hailstone)
endif()

install(TARGETS hailstone EXPORT hailstoneTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS hailstone-program RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/hailstone ${CMAKE_CURRENT_BINARY_DIR}/generated/hailstone
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} FILES_MATCHING PATTERN "*.hpp")

include(CMakePackageConfigHelpers)
set(package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/hailstone)
configure_package_config_file(cmake/hailstoneConfig.cmake.in hailstoneConfig.cmake INSTALL_DESTINATION ${package_dir})
write_basic_package_version_file(hailstoneConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(EXPORT hailstoneTargets NAMESPACE hailstone:: DESTINATION ${package_dir})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/hailstoneConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/hailstoneConfigVersion.cmake
  DESTINATION ${package_dir})

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
