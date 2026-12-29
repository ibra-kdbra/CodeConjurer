cmake_minimum_required(VERSION 3.16...3.28)
project(cgen VERSION 1.0.0 LANGUAGES CXX)

if(NOT UNIX)
  message(FATAL_ERROR "cgen needs a POSIX system")
endif()

include(CTest)
include(GNUInstallDirs)

option(CGEN_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(CGEN_FULL_MATRIX "Test every combination of language, kind, build system and compiler" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra)
if(CGEN_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# The templates and the texts of the licences become a part of the program.
add_executable(cgen_embed tools/embed.cpp)
file(GLOB_RECURSE data_files CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/templates/*" "${PROJECT_SOURCE_DIR}/licenses/*.txt")
add_custom_command(
  OUTPUT "${PROJECT_BINARY_DIR}/embedded.cpp"
  COMMAND cgen_embed "${PROJECT_BINARY_DIR}/embedded.cpp"
    embedded_templates "${PROJECT_SOURCE_DIR}/templates"
    embedded_licenses "${PROJECT_SOURCE_DIR}/licenses"
  DEPENDS cgen_embed ${data_files}
  COMMENT "Embedding templates and licences"
  VERBATIM)

# Everything that needs no terminal, no other program and no files.
add_library(cgen_core STATIC
  src/core/filters.cpp
  src/core/license.cpp
  src/core/name.cpp
  src/core/options.cpp
  src/core/project.cpp
  src/core/reserved_names.cpp
  src/core/template.cpp
  src/core/text.cpp
  "${PROJECT_BINARY_DIR}/embedded.cpp")
target_include_directories(cgen_core PUBLIC src)

add_library(cgen_app STATIC
  src/app/app.cpp
  src/app/files.cpp
  src/app/git.cpp
  src/app/process.cpp
  src/app/prompt.cpp
  src/app/signals.cpp)
target_link_libraries(cgen_app PUBLIC cgen_core)

add_executable(cgen src/app/main.cpp)
target_link_libraries(cgen PRIVATE cgen_app)
install(TARGETS cgen RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
