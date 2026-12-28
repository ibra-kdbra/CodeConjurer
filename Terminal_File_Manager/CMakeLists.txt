cmake_minimum_required(VERSION 3.16...4.0)
project(tfm VERSION 1.0.0 DESCRIPTION "A file manager for the terminal" LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
include(GNUInstallDirs)

function(tfm_warnings target)
  target_compile_options(${target} PRIVATE -Wall -Wextra)
endfunction()

# Everything except the connection to a real terminal and main(), so that the tests can use it.
add_library(tfm_core STATIC
  src/files/entry.cpp
  src/files/order.cpp
  src/files/os.cpp
  src/files/paths.cpp
  src/files/preview.cpp
  src/files/transfer.cpp
  src/files/trash.cpp
  src/model/background.cpp
  src/model/browser.cpp
  src/model/listing.cpp
  src/model/operations.cpp
  src/model/permissions.cpp
  src/options.cpp
  src/start.cpp
  src/term/canvas.cpp
  src/term/keys.cpp
  src/term/line_editor.cpp
  src/term/painter.cpp
  src/term/terminal_type.cpp
  src/term/text.cpp
  src/ui/app.cpp
  src/ui/commands.cpp
  src/ui/view.cpp
)
target_include_directories(tfm_core PUBLIC src)
# Files of more than 2 GiB also on 32-bit systems.
target_compile_definitions(tfm_core PUBLIC _FILE_OFFSET_BITS=64)
target_link_libraries(tfm_core PUBLIC Threads::Threads)
tfm_warnings(tfm_core)

add_library(tfm_terminal STATIC src/term/session.cpp)
target_link_libraries(tfm_terminal PUBLIC tfm_core)
tfm_warnings(tfm_terminal)

add_executable(tfm src/child.cpp src/interactive.cpp src/main.cpp)
target_link_libraries(tfm PRIVATE tfm_terminal)
target_compile_definitions(tfm PRIVATE TFM_VERSION="${PROJECT_VERSION}")
tfm_warnings(tfm)

install(TARGETS tfm RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES tfm.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)

include(CTest)
if(BUILD_TESTING AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
  add_subdirectory(tests)
endif()
