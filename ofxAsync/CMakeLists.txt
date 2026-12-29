cmake_minimum_required(VERSION 3.16...3.28)
project(ofxAsync VERSION 1.0.0 DESCRIPTION "Background tasks for openFrameworks and other programs" LANGUAGES CXX)

# openFrameworks does not use this file: its own build system takes everything from src/.

include(GNUInstallDirs)
include(CTest)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Type of build" FORCE)
endif()

find_package(Threads REQUIRED)

# The library consists of headers only and needs nothing but the standard library.
add_library(background INTERFACE)
add_library(background::background ALIAS background)
target_compile_features(background INTERFACE cxx_std_17)
target_include_directories(background INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(background INTERFACE Threads::Threads)

add_executable(console-example console-example/main.cpp)
target_compile_options(console-example PRIVATE -Wall -Wextra)
target_link_libraries(console-example PRIVATE background)

install(TARGETS background EXPORT background)
install(FILES
    src/background.h
    src/background_engine.h
    src/background_errors.h
    src/background_task.h
    src/background_token.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT background NAMESPACE background:: FILE background-targets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/background)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/background-config.cmake
"include(CMakeFindDependencyMacro)
find_dependency(Threads)
include(\${CMAKE_CURRENT_LIST_DIR}/background-targets.cmake)
")
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/background-config.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/background)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
