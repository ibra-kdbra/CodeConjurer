# A project that knows nothing of the pattern collection but the installed package.
cmake_minimum_required(VERSION 3.16)
project(user_of_patternkit LANGUAGES CXX)

find_package(patternkit 1.0 REQUIRED)

add_executable(user_program main.cpp)
target_link_libraries(user_program PRIVATE patternkit::patternkit)
