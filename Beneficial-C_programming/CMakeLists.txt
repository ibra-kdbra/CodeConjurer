cmake_minimum_required(VERSION 3.16...3.28)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/version.h" version_line REGEX "define C_VERSION")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" version "${version_line}")
project(c_command VERSION "${version}" DESCRIPTION "Runs C and C++ source files like scripts" LANGUAGES C)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "Build in a directory of its own: cmake -S . -B build")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
include(GNUInstallDirs)
include(CTest)

add_library(c_parts STATIC
    src/base.c src/build.c src/digest.c src/makefile.c src/options.c src/place.c
    src/process.c src/record.c src/request.c src/store.c src/words.c)
target_include_directories(c_parts PUBLIC src)
target_compile_features(c_parts PUBLIC c_std_11)
target_compile_options(c_parts PUBLIC -Wall -Wextra)

add_executable(c_command src/main.c)
set_target_properties(c_command PROPERTIES OUTPUT_NAME c)
target_link_libraries(c_command PRIVATE c_parts)

configure_file(doc/c.1.in c.1 @ONLY)
install(TARGETS c_command RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/c.1" DESTINATION "${CMAKE_INSTALL_MANDIR}/man1")

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
