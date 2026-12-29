cmake_minimum_required(VERSION 3.16...3.28)

project(vitefa VERSION 1.0.0 LANGUAGES CXX
        DESCRIPTION "Configuration centre: change a setting once, read it from shared memory everywhere")

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "vitefa needs Linux (shared memory files, epoll, futex). This system is ${CMAKE_SYSTEM_NAME}.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(CMakePackageConfigHelpers)
include(CTest)
include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(vitefa_warnings INTERFACE)
target_compile_options(vitefa_warnings INTERFACE $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra>)

# Rules and data structures only: no files, no sockets.
add_library(vitefa_core STATIC
  src/core/bytes.cpp
  src/core/config.cpp
  src/core/database.cpp
  src/core/image.cpp
  src/core/json.cpp
  src/core/model.cpp
  src/core/protocol.cpp
  src/core/store.cpp
  src/core/text.cpp)
target_include_directories(vitefa_core PUBLIC src)
target_link_libraries(vitefa_core PRIVATE vitefa_warnings)

# Files, times and the shared memory file: needs Linux, but no other packages.
add_library(vitefa_system STATIC
  src/agent/publisher.cpp
  src/system/file.cpp
  src/system/log.cpp
  src/system/loop.cpp)
target_link_libraries(vitefa_system PUBLIC vitefa_core PRIVATE vitefa_warnings)

# The library for applications. Only its C functions are visible from outside.
add_library(vitefa_reader SHARED src/reader/reader.cpp src/core/bytes.cpp src/core/image.cpp)
add_library(vitefa::reader ALIAS vitefa_reader)
target_include_directories(vitefa_reader PRIVATE src PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(vitefa_reader PRIVATE Threads::Threads $<BUILD_INTERFACE:vitefa_warnings>)
set_target_properties(vitefa_reader PROPERTIES
  EXPORT_NAME reader
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)

find_package(OpenSSL 3.0 QUIET)
if(OpenSSL_FOUND)
  configure_file(src/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h @ONLY)
  add_library(vitefa_service STATIC
    src/agent/agent.cpp
    src/agent/hook.cpp
    src/net/channel.cpp
    src/net/dialer.cpp
    src/net/tls.cpp
    src/server/replica.cpp
    src/server/server.cpp)
  target_include_directories(vitefa_service PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/generated)
  target_link_libraries(vitefa_service PUBLIC vitefa_system PRIVATE OpenSSL::SSL Threads::Threads vitefa_warnings)

  add_executable(vitefa
    src/cli/administration.cpp
    src/cli/arguments.cpp
    src/cli/client.cpp
    src/cli/format.cpp
    src/cli/main.cpp
    src/cli/read.cpp
    src/cli/services.cpp
    src/reader/reader.cpp)  # inside, so that the program runs wherever it is copied to
  target_include_directories(vitefa PRIVATE include)
  target_link_libraries(vitefa PRIVATE vitefa_service vitefa_warnings)
else()
  message(STATUS "OpenSSL 3 was not found (Ubuntu: libssl-dev). Only the core and the reader library are built, not the program.")
endif()

# ---- Installation ----

install(TARGETS vitefa_reader EXPORT vitefa_reader LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/vitefa DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

set(package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/vitefa_reader)
install(EXPORT vitefa_reader NAMESPACE vitefa:: FILE vitefa_reader-targets.cmake DESTINATION ${package_dir})
configure_package_config_file(packaging/vitefa_reader-config.cmake.in vitefa_reader-config.cmake INSTALL_DESTINATION ${package_dir})
write_basic_package_version_file(vitefa_reader-config-version.cmake COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/vitefa_reader-config.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/vitefa_reader-config-version.cmake
  DESTINATION ${package_dir})
install(FILES man/vitefa_reader.3 DESTINATION ${CMAKE_INSTALL_MANDIR}/man3)

set(VITEFA_HAS_PROGRAM OFF)
if(TARGET vitefa)
  set(VITEFA_HAS_PROGRAM ON)
  install(TARGETS vitefa RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES man/vitefa.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
  install(FILES man/vitefa.conf.5 DESTINATION ${CMAKE_INSTALL_MANDIR}/man5)
  install(FILES packaging/vitefa.sysusers DESTINATION lib/sysusers.d RENAME vitefa.conf)
  install(FILES examples/server.conf examples/agent.conf examples/client.conf examples/shop.cpp DESTINATION ${CMAKE_INSTALL_DOCDIR}/examples)
  install(PROGRAMS examples/shop.sh DESTINATION ${CMAKE_INSTALL_DOCDIR}/examples)
endif()
configure_file(packaging/install.cmake.in install_files.cmake @ONLY)
install(SCRIPT ${CMAKE_CURRENT_BINARY_DIR}/install_files.cmake)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
