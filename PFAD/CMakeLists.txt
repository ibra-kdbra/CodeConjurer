cmake_minimum_required(VERSION 3.16...3.28)
project(calltrace VERSION 1.0.0 DESCRIPTION "Reports the function calls of a program" LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$"
   OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR
        "calltrace works on 64-bit x86 Linux only; this is ${CMAKE_SYSTEM_NAME} on ${CMAKE_SYSTEM_PROCESSOR}. "
        "The README names the parts that another processor needs.")
endif()

include(GNUInstallDirs)
include(CTest)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Type of build" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(ZLIB REQUIRED)
find_path(ZSTD_INCLUDE_DIR zstd.h)
find_library(ZSTD_LIBRARY zstd)

add_library(calltrace_core STATIC
    src/binary/elf_file.cpp
    src/cli/options.cpp
    src/cli/program_search.cpp
    src/dwarf/argument_reader.cpp
    src/dwarf/debug_file.cpp
    src/dwarf/expression.cpp
    src/dwarf/frame_table.cpp
    src/dwarf/names.cpp
    src/dwarf/program.cpp
    src/dwarf/type_loader.cpp
    src/report/inspector.cpp
    src/report/output.cpp
    src/report/report.cpp
    src/report/selection.cpp
    src/trace/call_stack.cpp
    src/trace/instruction.cpp
    src/trace/module.cpp
    src/trace/process_memory.cpp
    src/trace/tracer.cpp
    src/values/calling_convention.cpp
    src/values/text.cpp
    src/values/type.cpp
    src/values/value.cpp
    src/values/value_reader.cpp)
target_include_directories(calltrace_core PUBLIC src)
target_compile_options(calltrace_core PRIVATE -Wall -Wextra)
target_compile_definitions(calltrace_core PUBLIC CALLTRACE_VERSION="${PROJECT_VERSION}")
target_link_libraries(calltrace_core PRIVATE ZLIB::ZLIB)
if(ZSTD_INCLUDE_DIR AND ZSTD_LIBRARY)
    target_compile_definitions(calltrace_core PRIVATE CALLTRACE_HAVE_ZSTD)
    target_include_directories(calltrace_core PRIVATE ${ZSTD_INCLUDE_DIR})
    target_link_libraries(calltrace_core PRIVATE ${ZSTD_LIBRARY})
else()
    message(STATUS "zstd was not found: debug information compressed with it cannot be read")
endif()

add_executable(calltrace src/main.cpp)
target_compile_options(calltrace PRIVATE -Wall -Wextra)
target_link_libraries(calltrace PRIVATE calltrace_core)

install(TARGETS calltrace RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES man/calltrace.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)

option(CALLTRACE_BUILD_EXAMPLES "Build the example programs" ON)
if(CALLTRACE_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
