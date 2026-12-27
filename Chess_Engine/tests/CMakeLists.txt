find_package(GTest QUIET)
if (NOT GTest_FOUND)
  message(STATUS "GoogleTest not found, downloading it")
  include(FetchContent)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
  )
  FetchContent_MakeAvailable(googletest)
endif()
# An installed GoogleTest has another name for CMake before 3.20
set(gtest_target GTest::gtest)
if (NOT TARGET GTest::gtest AND TARGET GTest::GTest)
  set(gtest_target GTest::GTest)
endif()

add_executable(chess_tests
  main.cpp
  art_test.cpp
  bitboard_test.cpp
  board_test.cpp
  evaluate_test.cpp
  perft_test.cpp
  position_test.cpp
  search_test.cpp
  sounds_test.cpp
  uci_test.cpp
)
target_link_libraries(chess_tests PRIVATE chess_engine chess_art ${gtest_target})
target_compile_options(chess_tests PRIVATE -Wall -Wextra)
# Some tests talk to the real program
if (UNIX)
  target_sources(chess_tests PRIVATE uci_process_test.cpp)
  target_compile_definitions(chess_tests PRIVATE CHESS_UCI_PROGRAM="$<TARGET_FILE:chess_uci>")
  add_dependencies(chess_tests chess_uci)
endif()

include(GoogleTest)
gtest_discover_tests(chess_tests DISCOVERY_TIMEOUT 60)

# The programs themselves, as they are started by an interface or in a terminal
add_test(NAME uci_session
  COMMAND ${CMAKE_COMMAND}
    -DPROGRAM=$<TARGET_FILE:chess_uci>
    -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/uci_session.txt
    -P ${CMAKE_CURRENT_SOURCE_DIR}/uci_session.cmake
)
add_test(NAME perft_cli
  COMMAND ${CMAKE_COMMAND}
    -DPROGRAM=$<TARGET_FILE:chess_perft>
    -P ${CMAKE_CURRENT_SOURCE_DIR}/perft_cli.cmake
)
# What can be checked of the board without a screen
if (TARGET chess_gui AND UNIX AND NOT APPLE)
  add_test(NAME gui_cli
    COMMAND ${CMAKE_COMMAND}
      -DPROGRAM=$<TARGET_FILE:chess_gui>
      -P ${CMAKE_CURRENT_SOURCE_DIR}/gui_cli.cmake
  )
endif()
# The scripts are optional, and so is their test
find_package(Python3 QUIET COMPONENTS Interpreter)
if (Python3_Interpreter_FOUND)
  execute_process(COMMAND ${Python3_EXECUTABLE} -c "import chess.engine" RESULT_VARIABLE no_python_chess OUTPUT_QUIET ERROR_QUIET)
  if (no_python_chess EQUAL 0)
    add_test(NAME match_cli
      COMMAND ${CMAKE_COMMAND}
        -DPYTHON=${Python3_EXECUTABLE}
        -DSCRIPT=${PROJECT_SOURCE_DIR}/tools/match.py
        -DPROGRAM=$<TARGET_FILE:chess_uci>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/match_cli.cmake
    )
  endif()
endif()
