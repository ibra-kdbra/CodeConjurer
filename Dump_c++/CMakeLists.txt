cmake_minimum_required(VERSION 3.16...3.28)
project(abidump VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Kind of build" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(abidump_options INTERFACE)
if(MSVC)
  target_compile_options(abidump_options INTERFACE /W4 /utf-8)
else()
  target_compile_options(abidump_options INTERFACE -Wall -Wextra)
endif()

# Works on bytes in memory: no files, no terminal.
add_library(abidump_core STATIC
  src/core/archive.cpp
  src/core/binary.cpp
  src/core/byte_view.cpp
  src/core/class_catalog.cpp
  src/core/class_report.cpp
  src/core/comparison.cpp
  src/core/elf_file.cpp
  src/core/exports.cpp
  src/core/isolated_worker.cpp
  src/core/json_writer.cpp
  src/core/loaded_image.cpp
  src/core/machine.cpp
  src/core/name_notes.cpp
  src/core/name_pattern.cpp
  src/core/readable_names.cpp
  src/core/symbol_index.cpp
  src/core/symbol_report.cpp
  src/core/table_report.cpp
  src/core/text.cpp
  src/core/virtual_tables.cpp)
target_include_directories(abidump_core PUBLIC src/core)
target_link_libraries(abidump_core PRIVATE abidump_options)

add_executable(abidump src/app/main.cpp src/app/command_line.cpp src/app/files.cpp)
target_link_libraries(abidump PRIVATE abidump_core abidump_options)
if(MINGW)
  # Long names need some stack while they are translated; the default on Windows is 1 MiB.
  target_link_options(abidump PRIVATE -Wl,--stack,8388608)
endif()

include(GNUInstallDirs)
install(TARGETS abidump RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
