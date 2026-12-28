cmake_minimum_required(VERSION 3.16...3.28)
project(mojan VERSION 1.0.0 DESCRIPTION "Small text editor for the terminal" LANGUAGES C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if(NOT DEFINED CMAKE_C_STANDARD)
  set(CMAKE_C_STANDARD 17)
endif()
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(GNUInstallDirs)

add_library(mojan-core STATIC
  src/doc.c src/editor.c src/fileio.c src/find.c src/highlight.c src/history.c src/keys.c
  src/mem.c src/replay.c src/screen.c src/syntax.c src/text.c src/utf8.c src/words.c)
target_include_directories(mojan-core PUBLIC src)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(mojan-core PUBLIC -Wall -Wextra -pedantic)
endif()

add_library(mojan-terminal STATIC src/session.c src/terminal.c)
target_link_libraries(mojan-terminal PUBLIC mojan-core)

add_executable(mojan src/main.c)
target_link_libraries(mojan PRIVATE mojan-terminal)

install(TARGETS mojan RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES mojan.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
# The licence lies in the main directory of the repository.
foreach(licence LICENSE ../LICENSE)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${licence})
    install(FILES ${licence} DESTINATION ${CMAKE_INSTALL_DOCDIR})
    break()
  endif()
endforeach()

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
