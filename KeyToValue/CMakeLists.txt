cmake_minimum_required(VERSION 3.16...3.28)

project(KeyToValue VERSION 1.0.0 LANGUAGES C
        DESCRIPTION "Library and tool for K2V configuration files")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(BUILD_SHARED_LIBS "Build k2v as a shared library" OFF)
option(K2V_BUILD_FUZZER "Build the libFuzzer target (needs Clang)" OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(CMakePackageConfigHelpers)
include(CTest)
include(GNUInstallDirs)

add_library(k2v
  src/convert.c
  src/document.c
  src/file.c
  src/index.c
  src/line.c
  src/memory.c
  src/read.c
  src/text.c)
add_library(k2v::k2v ALIAS k2v)
target_include_directories(k2v
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE src)
set_target_properties(k2v PROPERTIES
  C_VISIBILITY_PRESET hidden
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR})

add_executable(k2v_tool tool/main.c)
set_target_properties(k2v_tool PROPERTIES OUTPUT_NAME k2v)
target_link_libraries(k2v_tool PRIVATE k2v)

add_executable(k2v_example examples/server.c)
target_link_libraries(k2v_example PRIVATE k2v)

set(k2v_targets k2v k2v_tool k2v_example)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(K2V_BUILD_FUZZER)
  add_executable(k2v_fuzz fuzz/fuzz_load.c)
  target_link_libraries(k2v_fuzz PRIVATE k2v)
  target_compile_options(k2v PRIVATE -fsanitize=fuzzer-no-link,address,undefined)
  target_compile_options(k2v_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
  target_link_options(k2v PUBLIC -fsanitize=address,undefined)
  target_link_options(k2v_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
  list(APPEND k2v_targets k2v_fuzz)
endif()

foreach(target IN LISTS k2v_targets)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

install(TARGETS k2v EXPORT k2vTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS k2v_tool RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/k2v DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT k2vTargets NAMESPACE k2v::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/k2v)
configure_package_config_file(cmake/k2vConfig.cmake.in k2vConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/k2v)
write_basic_package_version_file(k2vConfigVersion.cmake
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/k2vConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/k2vConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/k2v)
