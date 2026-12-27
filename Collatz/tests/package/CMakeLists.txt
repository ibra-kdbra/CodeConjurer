# A separate project that uses the installed library.
cmake_minimum_required(VERSION 3.16...3.28)
project(hailstone_consumer LANGUAGES CXX)
find_package(hailstone 1.0 REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE hailstone::hailstone)
