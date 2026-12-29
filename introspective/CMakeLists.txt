cmake_minimum_required(VERSION 3.16...3.28)

# The version is written down once, in the header.
file(STRINGS include/introspective.h version_line REGEX "^#define INTROSPECTIVE_VERSION \"")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" introspective_version "${version_line}")

project(introspective VERSION ${introspective_version} LANGUAGES CXX
    DESCRIPTION "Reflection for C++20 classes at compile time, and bindings for script languages")

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(introspective_is_main OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(introspective_is_main ON)
    if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
    endif()
endif()
option(INTROSPECTIVE_BUILD_EXAMPLES "Build the examples" ${introspective_is_main})
option(INTROSPECTIVE_BUILD_TESTS "Build the tests" ${introspective_is_main})
option(INTROSPECTIVE_INSTALL "Generate the install rules" ${introspective_is_main})

add_library(introspective INTERFACE)
add_library(introspective::introspective ALIAS introspective)
target_compile_features(introspective INTERFACE cxx_std_20)
target_include_directories(introspective INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

if(INTROSPECTIVE_BUILD_EXAMPLES OR INTROSPECTIVE_BUILD_TESTS)
    # Both are optional. LUA_INCLUDE_DIR and LUA_LIBRARIES can be given if Lua is at an unusual place.
    find_package(Lua 5.4)
    if(CMAKE_VERSION VERSION_LESS 3.18)
        find_package(Python3 COMPONENTS Interpreter Development)
    else()
        find_package(Python3 COMPONENTS Interpreter Development.Module)
    endif()

    add_library(introspective_warnings INTERFACE)
    target_compile_options(introspective_warnings INTERFACE
        $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>)
endif()

if(INTROSPECTIVE_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(INTROSPECTIVE_INSTALL)
    install(FILES include/introspective.h include/introspective_lua.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(TARGETS introspective EXPORT introspectiveTargets)
    install(EXPORT introspectiveTargets NAMESPACE introspective::
        DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/introspective)
    configure_package_config_file(cmake/introspectiveConfig.cmake.in introspectiveConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/introspective)
    write_basic_package_version_file(introspectiveConfigVersion.cmake
        COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/introspectiveConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/introspectiveConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/introspective)
endif()

if(INTROSPECTIVE_BUILD_TESTS)
    include(CTest)
    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
endif()
