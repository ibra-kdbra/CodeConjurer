cmake_minimum_required(VERSION 3.16...4.0)
project(consumer LANGUAGES CXX)

if(EMBED)
  # The other way: the sources as a part of this project. Only the library may come with them.
  add_subdirectory("${EMBED}" regauto)
  if(TARGET regauto_tests OR TARGET regauto_program OR CMAKE_BUILD_TYPE STREQUAL "Release")
    message(FATAL_ERROR "regauto has added more than its library")
  endif()
else()
  find_package(regauto 1.0 REQUIRED)
endif()
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE regauto::regauto)
