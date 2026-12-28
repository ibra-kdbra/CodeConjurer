# The behavioral patterns. This folder can be built alone or as a part of the project.
cmake_minimum_required(VERSION 3.16)
project(behavioral_patterns LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../cmake/PatternCategory.cmake)
add_pattern_category(behavioral
  chain_of_responsibility
  command
  interpreter
  iterator
  mediator
  memento
  observer
  state
  strategy
  template_method
  visitor
)
