cmake_minimum_required(VERSION 3.16...3.28)
project(SimpleCode VERSION 1.0.0 DESCRIPTION "Classic algorithms and data structures to run and to watch"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Type of the build" FORCE)
endif()

option(BUILD_WINDOWS "Build the window program algoview (needs Qt 6 or Qt 5.15)" ON)
set(QT_MAJOR "" CACHE STRING "Use this version of Qt, 5 or 6; empty: the newest one that is found")
set(SANITIZE "" CACHE STRING "Sanitizers for all programs, for example address,undefined")

include(GNUInstallDirs)
include(CTest)

add_library(warnings INTERFACE)
if(MSVC)
  target_compile_options(warnings INTERFACE /W4 /utf-8 /permissive-)
else()
  target_compile_options(warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()
if(SANITIZE)
  add_compile_options(-fsanitize=${SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${SANITIZE})
endif()

# -- The methods, without any knowledge of terminals and windows -------------------------------------

add_library(algocore STATIC
  src/core/big.cpp
  src/core/utf8.cpp
  src/core/wide.cpp
  src/methods/balance.cpp
  src/methods/bellman_ford.cpp
  src/methods/binary_search.cpp
  src/methods/bipartite.cpp
  src/methods/brackets.cpp
  src/methods/breadth_first.cpp
  src/methods/centroid.cpp
  src/methods/change.cpp
  src/methods/change_ways.cpp
  src/methods/depth_first.cpp
  src/methods/dijkstra.cpp
  src/methods/edit_distance.cpp
  src/methods/factorial.cpp
  src/methods/floyd_warshall.cpp
  src/methods/grid_path.cpp
  src/methods/inversions.cpp
  src/methods/jump_search.cpp
  src/methods/knapsack.cpp
  src/methods/linear_search.cpp
  src/methods/longest_common_subsequence.cpp
  src/methods/matrix_search.cpp
  src/methods/max_subarray.cpp
  src/methods/min_jumps.cpp
  src/methods/missing_subsequence.cpp
  src/methods/multiply.cpp
  src/methods/neighbours.cpp
  src/methods/reduce_to_one.cpp
  src/methods/refuel.cpp
  src/methods/ropes.cpp
  src/methods/rotting.cpp
  src/methods/search_tree_ancestor.cpp
  src/methods/sort_counting.cpp
  src/methods/sort_heap.cpp
  src/methods/sort_merge.cpp
  src/methods/sort_quick.cpp
  src/methods/sort_simple.cpp
  src/methods/squares.cpp
  src/methods/strong_components.cpp
  src/methods/wheels.cpp
  src/methods/window_max.cpp
  src/pages/binary_tree_page.cpp
  src/pages/page.cpp
  src/pages/picture.cpp
  src/pages/sequence_pages.cpp
  src/pages/sketch.cpp
  src/pages/theme.cpp
  src/pages/tree_pages.cpp
  src/pages/wheels_page.cpp
  src/structures/binary_tree.cpp
  src/structures/search_tree.cpp
  src/structures/trie.cpp)
target_include_directories(algocore PUBLIC src)
target_link_libraries(algocore PRIVATE warnings)

# -- The console program -----------------------------------------------------------------------------

set(pages_source "${CMAKE_CURRENT_BINARY_DIR}/help_pages.cpp")
file(GLOB pages CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/docs/problems/*.md")
add_custom_command(
  OUTPUT "${pages_source}"
  COMMAND "${CMAKE_COMMAND}" "-DPAGES=${CMAKE_CURRENT_SOURCE_DIR}/docs/problems" "-DOUTPUT=${pages_source}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedPages.cmake"
  DEPENDS ${pages} cmake/EmbedPages.cmake
  VERBATIM)

add_executable(algo
  src/console/answer.cpp
  src/console/input.cpp
  src/console/main.cpp
  src/console/memory_guard.cpp
  src/console/problem.cpp
  src/console/problems_amounts.cpp
  src/console/problems_graphs.cpp
  src/console/problems_lists.cpp
  src/console/problems_searches.cpp
  src/console/problems_texts.cpp
  "${pages_source}")
target_link_libraries(algo PRIVATE algocore warnings)
target_compile_definitions(algo PRIVATE ALGO_VERSION="${PROJECT_VERSION}")

# -- The window program ------------------------------------------------------------------------------

set(window_ready OFF)
if(BUILD_WINDOWS)
  foreach(major IN ITEMS 6 5)
    if(NOT window_ready AND (QT_MAJOR STREQUAL "" OR QT_MAJOR STREQUAL major))
      find_package(Qt${major} QUIET COMPONENTS Widgets)
      if(Qt${major}_FOUND AND Qt${major}_VERSION VERSION_GREATER_EQUAL 5.15)
        set(window_ready ON)
        set(qt Qt${major})
      endif()
    endif()
  endforeach()
  if(window_ready)
    message(STATUS "The window program is built with Qt ${${qt}_VERSION}")
  else()
    message(STATUS "Qt 6 or Qt 5.15 with the module Widgets was not found: only the console program is built")
  endif()
endif()

if(window_ready)
  add_library(windowparts STATIC
    src/window/canvas.cpp
    src/window/canvas.hpp
    src/window/main_window.cpp
    src/window/main_window.hpp
    src/window/options.cpp
    src/window/style.cpp)
  set_target_properties(windowparts PROPERTIES AUTOMOC ON)
  target_link_libraries(windowparts PUBLIC algocore ${qt}::Widgets PRIVATE warnings)

  add_executable(algoview src/window/main.cpp)
  set_target_properties(algoview PROPERTIES WIN32_EXECUTABLE ON)
  target_link_libraries(algoview PRIVATE windowparts warnings)
  target_compile_definitions(algoview PRIVATE ALGO_VERSION="${PROJECT_VERSION}")
endif()

# -- Installation -----------------------------------------------------------------------------------

install(TARGETS algo RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES docs/algo.1 DESTINATION "${CMAKE_INSTALL_MANDIR}/man1")
install(FILES docs/algo.bash DESTINATION "${CMAKE_INSTALL_DATADIR}/bash-completion/completions" RENAME algo)
if(window_ready)
  install(TARGETS algoview RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" BUNDLE DESTINATION .)
  install(FILES docs/algoview.1 DESTINATION "${CMAKE_INSTALL_MANDIR}/man1")
  install(FILES data/algoview.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  install(FILES data/algoview.svg DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
  install(FILES examples/tree.txt examples/list.txt DESTINATION "${CMAKE_INSTALL_DOCDIR}/examples")
endif()

# -- Tests ------------------------------------------------------------------------------------------

if(BUILD_TESTING)
  find_package(GTest QUIET)
  if(NOT GTest_FOUND)
    message(STATUS "GoogleTest was not found on this system, it is downloaded")
    include(FetchContent)
    FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
  endif()

  add_executable(methods_test
    tests/graphs_test.cpp
    tests/lists_test.cpp
    tests/numbers_test.cpp
    tests/texts_test.cpp)
  target_link_libraries(methods_test PRIVATE algocore warnings GTest::gtest_main)
  add_test(NAME methods COMMAND methods_test)

  add_executable(pages_test tests/pages_test.cpp tests/structures_test.cpp)
  target_link_libraries(pages_test PRIVATE algocore warnings GTest::gtest_main)
  add_test(NAME pages COMMAND pages_test)

  if(window_ready)
    find_package(${qt} QUIET COMPONENTS Test)
    if(TARGET ${qt}::Test)
      add_executable(window_test tests/window_test.cpp)
      target_link_libraries(window_test PRIVATE windowparts warnings ${qt}::Test GTest::gtest)
      add_test(NAME window COMMAND window_test)
    else()
      message(STATUS "The module Test of Qt was not found: the window is not tested")
    endif()
  endif()

  find_package(Python3 3.8 QUIET COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME examples
             COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_examples.py" $<TARGET_FILE:algo>
                     "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME console
             COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_console.py" $<TARGET_FILE:algo>
                     "${CMAKE_CURRENT_SOURCE_DIR}")
    if(window_ready)
      add_test(NAME window_program
               COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_window.py" $<TARGET_FILE:algoview>
                       "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
  else()
    message(STATUS "Python 3 was not found: the programs are not tested from outside")
  endif()
endif()
