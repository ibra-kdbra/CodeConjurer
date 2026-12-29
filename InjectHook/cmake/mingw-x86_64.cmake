# Builds for 64-bit Windows on Linux:
#   cmake -S . -B build-win64 -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-x86_64.cmake
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)  # for GoogleTest
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++)
include(${CMAKE_CURRENT_LIST_DIR}/mingw.cmake)
