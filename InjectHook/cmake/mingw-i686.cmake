# Builds for 32-bit Windows on Linux:
#   cmake -S . -B build-win32 -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686.cmake
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR i686)
set(CMAKE_C_COMPILER i686-w64-mingw32-gcc)  # for GoogleTest
set(CMAKE_CXX_COMPILER i686-w64-mingw32-g++)
include(${CMAKE_CURRENT_LIST_DIR}/mingw.cmake)
