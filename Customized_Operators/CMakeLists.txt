cmake_minimum_required(VERSION 3.16...3.28)

# The version is written down once, in the header.
file(STRINGS include/opword/version.hpp version_line REGEX "^#define OPWORD_VERSION \"")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" opword_version "${version_line}")

project(opword VERSION ${opword_version} LANGUAGES CXX
    DESCRIPTION "Words as infix operators for C++17")

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(opword_is_main OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(opword_is_main ON)
    if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
    endif()
endif()
option(OPWORD_BUILD_DEMO "Build the program opword-demo" ${opword_is_main})
option(OPWORD_BUILD_TESTS "Build the tests" ${opword_is_main})
option(OPWORD_INSTALL "Generate the install rules" ${opword_is_main})

add_library(opword INTERFACE)
add_library(opword::opword ALIAS opword)
target_compile_features(opword INTERFACE cxx_std_17)
target_include_directories(opword INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

if(OPWORD_BUILD_DEMO)
    add_executable(opword-demo demo/demo.cpp)
    target_link_libraries(opword-demo PRIVATE opword::opword)
    target_compile_options(opword-demo PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra>)
endif()

if(OPWORD_INSTALL)
    install(DIRECTORY include/opword DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(TARGETS opword EXPORT opwordTargets)
    install(EXPORT opwordTargets NAMESPACE opword:: DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/opword)
    configure_package_config_file(cmake/opwordConfig.cmake.in opwordConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/opword)
    write_basic_package_version_file(opwordConfigVersion.cmake COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/opwordConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/opwordConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/opword)

    # `cmake --install --prefix` may choose another directory than the configured one, so the file for pkg-config finds
    # its prefix from its own place.
    if(IS_ABSOLUTE "${CMAKE_INSTALL_DATADIR}")
        set(opword_pc_prefix "${CMAKE_INSTALL_PREFIX}")
    else()
        file(RELATIVE_PATH opword_pc_prefix "/prefix/${CMAKE_INSTALL_DATADIR}/pkgconfig" /prefix)
        string(REGEX REPLACE "/$" "" opword_pc_prefix "\${pcfiledir}/${opword_pc_prefix}")
    endif()
    if(IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
        set(opword_pc_includedir "${CMAKE_INSTALL_INCLUDEDIR}")
    else()
        set(opword_pc_includedir "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
    endif()
    configure_file(cmake/opword.pc.in opword.pc @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/opword.pc DESTINATION ${CMAKE_INSTALL_DATADIR}/pkgconfig)
    if(OPWORD_BUILD_DEMO)
        install(TARGETS opword-demo RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()

if(OPWORD_BUILD_TESTS)
    include(CTest)
    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
endif()
