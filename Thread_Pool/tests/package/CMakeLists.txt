cmake_minimum_required(VERSION 3.16...4.0)
project(consumer LANGUAGES CXX)

if(EMBED)
  # The other way: the sources as a part of this project. Only the library may come with them.
  add_subdirectory("${EMBED}" crew)
  if(TARGET crew_tests OR TARGET crew_benchmark OR CMAKE_BUILD_TYPE STREQUAL "Release")
    message(FATAL_ERROR "crew has added more than its library")
  endif()
else()
  find_package(crew 1.0 REQUIRED)
endif()
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE crew::crew)
