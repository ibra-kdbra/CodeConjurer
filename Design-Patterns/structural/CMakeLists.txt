# The structural patterns. This folder can be built alone or as a part of the project.
cmake_minimum_required(VERSION 3.16)
project(structural_patterns LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../cmake/PatternCategory.cmake)
find_package(Threads REQUIRED)

set(CATEGORY_EXTRA_SOURCES report_parts.cpp)
add_pattern_category(structural
  adapter
  bridge
  composite
  decorator
  facade
  flyweight
  proxy
)
target_link_libraries(patterns_structural PUBLIC Threads::Threads)
