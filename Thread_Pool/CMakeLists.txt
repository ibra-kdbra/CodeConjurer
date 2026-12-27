cmake_minimum_required(VERSION 3.16...4.0)
project(crew VERSION 1.0.0 DESCRIPTION "A thread pool for many short jobs" LANGUAGES CXX)

# Used from another project with add_subdirectory(), only the library is wanted.
set(CREW_IS_MAIN_PROJECT OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(CREW_IS_MAIN_PROJECT ON)
endif()
if(CREW_IS_MAIN_PROJECT AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
option(CREW_BUILD_TESTS "Build the tests of crew" ${CREW_IS_MAIN_PROJECT})
option(CREW_BUILD_EXAMPLES "Build the example programs of crew" ${CREW_IS_MAIN_PROJECT})
option(CREW_BUILD_BENCHMARK "Build the benchmark of crew" ${CREW_IS_MAIN_PROJECT})

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# The library consists of headers. The target carries what a user needs: include path, C++17 and the thread library.
add_library(crew INTERFACE)
add_library(crew::crew ALIAS crew)
target_compile_features(crew INTERFACE cxx_std_17)
target_link_libraries(crew INTERFACE Threads::Threads)
target_include_directories(crew INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

function(crew_program target)
  add_executable(${target} ${ARGN})
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  target_link_libraries(${target} PRIVATE crew)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

if(CREW_BUILD_EXAMPLES)
  crew_program(crew_first_steps examples/first_steps.cpp)
  crew_program(crew_count_primes examples/count_primes.cpp)
  crew_program(crew_bounded_queue examples/bounded_queue.cpp)
endif()

if(CREW_BUILD_BENCHMARK)
  crew_program(crew_benchmark bench/benchmark.cpp)
endif()

if(CREW_BUILD_TESTS)
  include(CTest)
  if(BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()

install(TARGETS crew EXPORT crewTargets)
install(DIRECTORY include/crew DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
set(crew_package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/crew)
install(EXPORT crewTargets NAMESPACE crew:: DESTINATION ${crew_package_dir})
configure_package_config_file(cmake/crewConfig.cmake.in crewConfig.cmake INSTALL_DESTINATION ${crew_package_dir})
write_basic_package_version_file(crewConfigVersion.cmake COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/crewConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/crewConfigVersion.cmake
  DESTINATION ${crew_package_dir}
)
