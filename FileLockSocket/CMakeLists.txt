cmake_minimum_required(VERSION 3.16...3.28)
project(FileLockSocket VERSION 1.0.0 LANGUAGES CXX
        DESCRIPTION "Encrypt a file with a password, or hand it to another machine over TCP")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)

add_library(filelock_warnings INTERFACE)
target_compile_options(filelock_warnings INTERFACE -Wall -Wextra)

# Formats, files and the transfer protocol. Knows nothing about terminals, arguments or host names.
add_library(filelock_core STATIC
    lib/src/bytes.cpp
    lib/src/channel.cpp
    lib/src/container.cpp
    lib/src/crypto.cpp
    lib/src/failure.cpp
    lib/src/files.cpp
    lib/src/header.cpp
    lib/src/legacy.cpp
    lib/src/names.cpp
    lib/src/transfer.cpp)
target_include_directories(filelock_core PUBLIC lib/include PRIVATE lib/src)
target_link_libraries(filelock_core PUBLIC OpenSSL::Crypto PRIVATE filelock_warnings)

# The program without main(), so that the tests can reach its parts.
add_library(filelock_app STATIC
    app/commands.cpp
    app/console.cpp
    app/options.cpp
    app/password.cpp
    app/signals.cpp
    app/sockets.cpp)
target_include_directories(filelock_app PUBLIC app)
target_compile_definitions(filelock_app PRIVATE FILELOCK_VERSION="${PROJECT_VERSION}")
target_link_libraries(filelock_app PUBLIC filelock_core PRIVATE filelock_warnings)

add_executable(filelock app/main.cpp)
target_link_libraries(filelock PRIVATE filelock_app filelock_warnings)

install(TARGETS filelock RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
