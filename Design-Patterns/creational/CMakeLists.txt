# The creational patterns. This folder can be built alone or as a part of the project.
cmake_minimum_required(VERSION 3.16)
project(creational_patterns LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../cmake/PatternCategory.cmake)
find_package(Threads REQUIRED)

set(CATEGORY_EXTRA_SOURCES train.cpp)
set(CATEGORY_EXTRA_TESTS tests/train_test.cpp tests/singleton_globals_a.cpp tests/singleton_globals_b.cpp)
add_pattern_category(creational
  abstract_factory
  builder
  factory_method
  prototype
  singleton
)
target_link_libraries(patterns_creational PUBLIC Threads::Threads)
