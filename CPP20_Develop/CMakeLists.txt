cmake_minimum_required(VERSION 3.20...4.0)
project(kit VERSION 1.0.0 LANGUAGES CXX DESCRIPTION "Small building blocks for C++20 programs")

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(KIT_IS_MAIN_PROJECT ON)
else()
  set(KIT_IS_MAIN_PROJECT OFF)
endif()

option(KIT_TESTS "Build the tests of kit" ${KIT_IS_MAIN_PROJECT})
option(KIT_INSTALL "Make kit part of the installation" ${KIT_IS_MAIN_PROJECT})
option(KIT_FUZZ "Build the target for the fuzzer of Clang" OFF)

include(GNUInstallDirs)

# ---- one target for each part ----

# kit_part(<name> <needed parts>...) defines the target kit::<name>.
function(kit_part name)
  add_library(kit_${name} INTERFACE)
  add_library(kit::${name} ALIAS kit_${name})
  set_target_properties(kit_${name} PROPERTIES EXPORT_NAME ${name})
  target_compile_features(kit_${name} INTERFACE cxx_std_20)
  target_include_directories(kit_${name} INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
  foreach(needed IN LISTS ARGN)
    target_link_libraries(kit_${name} INTERFACE kit_${needed})
  endforeach()
  set_property(GLOBAL APPEND PROPERTY KIT_PARTS ${name})
endfunction()

kit_part(types)
kit_part(optional)
kit_part(arrays optional)
kit_part(sorted arrays)
kit_part(generator)
kit_part(text arrays)
kit_part(strong)
kit_part(enums arrays)
kit_part(tuple types)
kit_part(variant types)
kit_part(record types optional)
kit_part(compare types)
kit_part(hash strong types)
kit_part(stream strong types)
kit_part(format enums strong text)
kit_part(serialize arrays strong tuple types)
kit_part(signals)
get_property(KIT_PARTS GLOBAL PROPERTY KIT_PARTS)

# All parts that need nothing but the standard library.
kit_part(kit ${KIT_PARTS})

# {fmt} is only needed by programs that use this part.
kit_part(fmt enums strong text)
target_link_libraries(kit_fmt INTERFACE fmt::fmt)
if(NOT TARGET fmt::fmt)
  find_package(fmt QUIET)
  if(fmt_FOUND)
    set_target_properties(fmt::fmt PROPERTIES IMPORTED_GLOBAL TRUE)
  endif()
endif()
if(TARGET fmt::fmt)
  message(STATUS "kit: {fmt} was found, so kit::fmt can be used")
else()
  message(STATUS "kit: {fmt} was not found, so kit::fmt cannot be used (Debian and Ubuntu: libfmt-dev)")
endif()

# ---- installation ----

if(KIT_INSTALL)
  include(CMakePackageConfigHelpers)
  set(KIT_CMAKE_DIR "${CMAKE_INSTALL_DATADIR}/cmake/kit")
  install(DIRECTORY include/kit DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" FILES_MATCHING PATTERN "*.hpp")

  list(TRANSFORM KIT_PARTS PREPEND "kit_" OUTPUT_VARIABLE targets)
  install(TARGETS ${targets} kit_kit EXPORT kit-targets)
  install(EXPORT kit-targets NAMESPACE kit:: DESTINATION "${KIT_CMAKE_DIR}")
  install(TARGETS kit_fmt EXPORT kit-fmt-target)
  install(EXPORT kit-fmt-target NAMESPACE kit:: DESTINATION "${KIT_CMAKE_DIR}")

  configure_package_config_file(cmake/kit-config.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/kit-config.cmake"
    INSTALL_DESTINATION "${KIT_CMAKE_DIR}" NO_SET_AND_CHECK_MACRO)
  write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/kit-config-version.cmake"
    COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/kit-config.cmake" "${CMAKE_CURRENT_BINARY_DIR}/kit-config-version.cmake"
    DESTINATION "${KIT_CMAKE_DIR}")

  # The path from the file for pkg-config to the headers, so that the installed directory can be moved.
  if(IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}" OR IS_ABSOLUTE "${CMAKE_INSTALL_DATADIR}")
    set(KIT_PC_INCLUDE "${CMAKE_INSTALL_FULL_INCLUDEDIR}")
  else()
    file(RELATIVE_PATH KIT_PC_INCLUDE "/${CMAKE_INSTALL_DATADIR}/pkgconfig" "/${CMAKE_INSTALL_INCLUDEDIR}")
    string(PREPEND KIT_PC_INCLUDE "\${pcfiledir}/")
  endif()
  configure_file(cmake/kit.pc.in "${CMAKE_CURRENT_BINARY_DIR}/kit.pc" @ONLY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/kit.pc" DESTINATION "${CMAKE_INSTALL_DATADIR}/pkgconfig")

  # The licence lies here, or one directory above if kit is a part of a larger repository.
  foreach(licence IN ITEMS "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE")
    if(EXISTS "${licence}")
      install(FILES "${licence}" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/kit")
      break()
    endif()
  endforeach()
endif()

# ---- tests ----

if(KIT_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
if(KIT_FUZZ)
  add_subdirectory(fuzz)
endif()
