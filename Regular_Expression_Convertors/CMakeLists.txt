cmake_minimum_required(VERSION 3.16...4.0)
project(regauto VERSION 1.0.0 DESCRIPTION "Regular expressions as finite automata" LANGUAGES CXX)

# Used from another project with add_subdirectory(), only the library is wanted.
set(REGAUTO_IS_MAIN_PROJECT OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(REGAUTO_IS_MAIN_PROJECT ON)
endif()
option(REGAUTO_BUILD_TESTS "Build the tests of regauto" ${REGAUTO_IS_MAIN_PROJECT})
option(REGAUTO_BUILD_PROGRAMS "Build the command line program and the example of regauto" ${REGAUTO_IS_MAIN_PROJECT})

if(REGAUTO_IS_MAIN_PROJECT AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

function(regauto_settings target)
  target_compile_features(${target} PUBLIC cxx_std_17)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

add_library(regauto
  src/alphabet.cpp
  src/automaton.cpp
  src/automaton_access.hpp
  src/compare.cpp
  src/convert.cpp
  src/epsilon_removal.cpp
  src/error.cpp
  src/match.cpp
  src/minimization.cpp
  src/pattern.cpp
  src/render.cpp
  src/subset_construction.cpp
  src/symbol_set.cpp
  src/thompson.cpp
  src/unicode.cpp
  src/unicode_tables.hpp
)
add_library(regauto::regauto ALIAS regauto)
regauto_settings(regauto)
target_include_directories(regauto
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE src
)

if(REGAUTO_BUILD_PROGRAMS OR REGAUTO_BUILD_TESTS)
  # The program without main(), so that the tests can call it.
  add_library(regauto_cli STATIC app/cli.cpp app/cli.hpp)
  regauto_settings(regauto_cli)
  target_include_directories(regauto_cli PUBLIC app)
  target_compile_definitions(regauto_cli PRIVATE REGAUTO_VERSION="${PROJECT_VERSION}")
  target_link_libraries(regauto_cli PUBLIC regauto)

  add_executable(regauto_program app/main.cpp)
  regauto_settings(regauto_program)
  set_target_properties(regauto_program PROPERTIES OUTPUT_NAME regauto)
  target_link_libraries(regauto_program PRIVATE regauto_cli)

  add_executable(regauto_example examples/ticket_ids.cpp)
  regauto_settings(regauto_example)
  target_link_libraries(regauto_example PRIVATE regauto)

  # An installed program has to find the library if that is a shared one.
  file(RELATIVE_PATH regauto_library_dir ${CMAKE_INSTALL_FULL_BINDIR} ${CMAKE_INSTALL_FULL_LIBDIR})
  if(APPLE)
    set_target_properties(regauto_program PROPERTIES INSTALL_RPATH "@executable_path/${regauto_library_dir}")
  else()
    set_target_properties(regauto_program PROPERTIES INSTALL_RPATH "$ORIGIN/${regauto_library_dir}")
  endif()
  install(TARGETS regauto_program RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(REGAUTO_BUILD_TESTS)
  include(CTest)
  if(BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()

install(TARGETS regauto EXPORT regautoTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/regauto DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

set(regauto_package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/regauto)
install(EXPORT regautoTargets NAMESPACE regauto:: DESTINATION ${regauto_package_dir})
configure_package_config_file(cmake/regautoConfig.cmake.in regautoConfig.cmake
  INSTALL_DESTINATION ${regauto_package_dir})
write_basic_package_version_file(regautoConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/regautoConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/regautoConfigVersion.cmake
  DESTINATION ${regauto_package_dir}
)
