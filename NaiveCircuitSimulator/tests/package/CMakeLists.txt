# A separate project that uses the installed library.
cmake_minimum_required(VERSION 3.16...3.28)
project(nodewise_consumer LANGUAGES CXX)
find_package(nodewise 1.0 REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE nodewise::nodewise)
