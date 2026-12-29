# A program outside of the project. It does not say which C++ standard it needs, the package does.
cmake_minimum_required(VERSION 3.16)
project(consumer LANGUAGES CXX)

if(SOURCE_OF_INTROSPECTIVE)
    add_subdirectory("${SOURCE_OF_INTROSPECTIVE}" introspective)
    if(TARGET introspective_tests OR TARGET introspective_example_first)
        message(FATAL_ERROR "The tests or the examples are part of a project that only uses the library")
    endif()
else()
    find_package(introspective 1.0 REQUIRED)
endif()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE introspective::introspective)
