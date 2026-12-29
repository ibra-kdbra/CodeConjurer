# A program of its own that uses the installed library
cmake_minimum_required(VERSION 3.16...3.28)
project(Consumer LANGUAGES CXX)
find_package(FmPatches 1.0 REQUIRED)
add_executable(levels levels.cpp)
target_link_libraries(levels PRIVATE FmPatches::fmpatches)
