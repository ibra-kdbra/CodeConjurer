cmake_minimum_required(VERSION 3.16...4.0)
project(monitor VERSION 1.0.0 DESCRIPTION "A system monitor for the terminal" LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "This monitor reads the /proc file system of Linux and works on no other system")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(GNUInstallDirs)

function(monitor_warnings target)
  target_compile_options(${target} PRIVATE -Wall -Wextra)
endfunction()

# Everything except the connection to a real terminal and main(), so that the tests can use it.
add_library(monitor_core STATIC
  src/model/arrangement.cpp
  src/model/sampler.cpp
  src/model/units.cpp
  src/options.cpp
  src/proc/formats.cpp
  src/proc/reader.cpp
  src/proc/signals.cpp
  src/report/json_report.cpp
  src/report/text_report.cpp
  src/screen/monitor.cpp
  src/screen/table.cpp
  src/screen/view.cpp
  src/term/canvas.cpp
  src/term/keys.cpp
  src/term/line_editor.cpp
  src/term/painter.cpp
  src/term/terminal_type.cpp
  src/term/text.cpp
)
target_include_directories(monitor_core PUBLIC src)
monitor_warnings(monitor_core)

add_library(monitor_terminal STATIC src/term/session.cpp)
target_link_libraries(monitor_terminal PUBLIC monitor_core)
monitor_warnings(monitor_terminal)

add_executable(monitor src/interactive.cpp src/main.cpp)
target_link_libraries(monitor PRIVATE monitor_terminal)
target_compile_definitions(monitor PRIVATE MONITOR_VERSION="${PROJECT_VERSION}")
monitor_warnings(monitor)

install(TARGETS monitor RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES monitor.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)

include(CTest)
if(BUILD_TESTING AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
  add_subdirectory(tests)
endif()
