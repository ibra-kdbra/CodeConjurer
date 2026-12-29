# A program that uses the installed library.
cmake_minimum_required(VERSION 3.16)
project(example LANGUAGES CXX)

find_package(InjectHook 1.0 REQUIRED)
add_executable(example ../../examples/trace.cpp)
target_link_libraries(example PRIVATE InjectHook::injecthook)
