# The common part of the toolchain files for MinGW-w64. Programs are run with Wine if it is installed.
set(CMAKE_FIND_ROOT_PATH /usr/${CMAKE_SYSTEM_PROCESSOR}-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

find_program(HOOK_WINE NAMES wine wine64 PATHS /usr/lib/wine)
if(HOOK_WINE)
  # Wine keeps its files in the build directory. The version 9.0 of Ubuntu crashes if TMPDIR is set.
  set(CMAKE_CROSSCOMPILING_EMULATOR
    ${CMAKE_COMMAND} -E env --unset=TMPDIR WINEDEBUG=-all WINEPREFIX=${CMAKE_BINARY_DIR}/wine ${HOOK_WINE})
endif()
