cmake_minimum_required(VERSION 3.16...3.28)
project(JsonConverter VERSION 2.0.0 DESCRIPTION "Reads, builds, changes and writes JSON" LANGUAGES CXX)

# As a part of another project this directory adds the library and nothing else. Everything beyond
# that has to be asked for with the options below.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(JSONCONVERTER_IS_TOP_LEVEL ON)
  if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
  endif()
  include(CTest)  # provides BUILD_TESTING
  set(JSONCONVERTER_TESTS_DEFAULT ${BUILD_TESTING})
  option(BUILD_SHARED_LIBS "Build a shared library" OFF)
else()
  set(JSONCONVERTER_IS_TOP_LEVEL OFF)
  set(JSONCONVERTER_TESTS_DEFAULT OFF)
endif()

option(JSONCONVERTER_BUILD_TOOL "Build the command line tool jsonconv" ${JSONCONVERTER_IS_TOP_LEVEL})
option(JSONCONVERTER_BUILD_TESTS "Build the tests" ${JSONCONVERTER_TESTS_DEFAULT})
option(JSONCONVERTER_BUILD_BENCHMARK "Build the program that measures the speed" OFF)
option(JSONCONVERTER_BUILD_FUZZER "Build a libFuzzer target (needs Clang)" OFF)
option(JSONCONVERTER_INSTALL "Add install rules" ${JSONCONVERTER_IS_TOP_LEVEL})

# Numbers are read and written with the floating point part of <charconv>, which some standard
# libraries got years after the rest of C++17.
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_FLAGS_BEFORE "${CMAKE_REQUIRED_FLAGS}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
  set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -std=c++17")
elseif(MSVC)
  set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} /std:c++17")
endif()
check_cxx_source_compiles("
  #include <charconv>
  int main() {
    char text[] = \"0.5\";
    double number = 0;
    std::from_chars(text, text + 3, number);
    std::to_chars(text, text + 3, number, std::chars_format::scientific);
  }" JSONCONVERTER_HAS_FLOATING_CHARCONV)
set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS_BEFORE}")
if(NOT JSONCONVERTER_HAS_FLOATING_CHARCONV)
  message(FATAL_ERROR "JsonConverter needs a standard library with std::from_chars and std::to_chars for double, "
                      "for example the one of GCC 11 or newer.")
endif()

if(WIN32)
  set(JSONCONVERTER_FILE_SYSTEM src/file_system_windows.cpp)
else()
  set(JSONCONVERTER_FILE_SYSTEM src/file_system_posix.cpp)
endif()

add_library(JsonConverter
  src/compare.cpp
  src/error.cpp
  src/files.cpp
  src/formats.cpp
  src/name_index.cpp
  src/numbers.cpp
  src/object.cpp
  src/parser.cpp
  src/path.cpp
  src/position.cpp
  src/read.cpp
  src/utf8.cpp
  src/value.cpp
  src/version.cpp
  src/write.cpp
  ${JSONCONVERTER_FILE_SYSTEM})
add_library(JsonConverter::JsonConverter ALIAS JsonConverter)

include(GNUInstallDirs)
target_include_directories(JsonConverter PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(JsonConverter PUBLIC cxx_std_17)
target_compile_definitions(JsonConverter PRIVATE JSONCONVERTER_BUILDING JSONCONVERTER_VERSION="${PROJECT_VERSION}")
get_target_property(JSONCONVERTER_LIBRARY_TYPE JsonConverter TYPE)
if(JSONCONVERTER_LIBRARY_TYPE STREQUAL "STATIC_LIBRARY")
  target_compile_definitions(JsonConverter PUBLIC JSONCONVERTER_STATIC)
endif()
set_target_properties(JsonConverter PROPERTIES
  OUTPUT_NAME jsonconverter
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}
  CXX_EXTENSIONS OFF
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
  # So that the static library can also become a part of plugins and other shared libraries.
  set_target_properties(JsonConverter PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# Only for the targets of this project, never for a program that uses the library.
function(jsonconverter_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wconversion -Wshadow)
  endif()
endfunction()
jsonconverter_warnings(JsonConverter)

if(JSONCONVERTER_BUILD_TOOL)
  add_subdirectory(tool)
endif()
if(JSONCONVERTER_BUILD_BENCHMARK)
  add_subdirectory(bench)
endif()
if(JSONCONVERTER_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# ---- Use by other projects: installed, or straight from the build tree

include(CMakePackageConfigHelpers)
configure_package_config_file(cmake/JsonConverterConfig.cmake.in JsonConverterConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/JsonConverter)
write_basic_package_version_file(JsonConverterConfigVersion.cmake COMPATIBILITY SameMajorVersion)
export(TARGETS JsonConverter NAMESPACE JsonConverter:: FILE JsonConverterTargets.cmake)

if(JSONCONVERTER_INSTALL)
  install(TARGETS JsonConverter EXPORT JsonConverterTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
  install(DIRECTORY include/jsonconverter DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} FILES_MATCHING PATTERN "*.hpp")
  install(EXPORT JsonConverterTargets NAMESPACE JsonConverter::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/JsonConverter)
  install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/JsonConverterConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/JsonConverterConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/JsonConverter)

  # The paths in the pkg-config file are relative to it, so the installed files can be moved.
  set(JSONCONVERTER_PC_CFLAGS "")
  if(JSONCONVERTER_LIBRARY_TYPE STREQUAL "STATIC_LIBRARY")
    set(JSONCONVERTER_PC_CFLAGS " -DJSONCONVERTER_STATIC")
  endif()
  if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}" OR IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
    set(JSONCONVERTER_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
    set(JSONCONVERTER_PC_LIBDIR "${CMAKE_INSTALL_FULL_LIBDIR}")
    set(JSONCONVERTER_PC_INCLUDEDIR "${CMAKE_INSTALL_FULL_INCLUDEDIR}")
  else()
    file(RELATIVE_PATH JSONCONVERTER_PC_PREFIX "/${CMAKE_INSTALL_LIBDIR}/pkgconfig" "/")
    string(REGEX REPLACE "/$" "" JSONCONVERTER_PC_PREFIX "\${pcfiledir}/${JSONCONVERTER_PC_PREFIX}")
    set(JSONCONVERTER_PC_LIBDIR "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
    set(JSONCONVERTER_PC_INCLUDEDIR "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
  endif()
  configure_file(cmake/jsonconverter.pc.in jsonconverter.pc @ONLY)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/jsonconverter.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
endif()
