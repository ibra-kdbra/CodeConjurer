find_package(GTest QUIET)
if(TARGET GTest::Main AND NOT TARGET GTest::gtest_main)
  # The name of the library before CMake 3.20.
  add_library(GTest::gtest_main INTERFACE IMPORTED)
  set_target_properties(GTest::gtest_main PROPERTIES INTERFACE_LINK_LIBRARIES GTest::Main)
endif()
if(NOT GTest_FOUND AND HANGMAN_FETCH_GTEST)
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  if(NOT TARGET GTest::gtest_main)
    add_library(GTest::gtest_main ALIAS gtest_main)
  endif()
  set(GTest_FOUND TRUE)
endif()
if(NOT GTest_FOUND)
  message(STATUS "Hangman: GoogleTest not found (Debian, Ubuntu: libgtest-dev), the tests are not built; "
                 "-DHANGMAN_FETCH_GTEST=ON downloads it")
  return()
endif()

include(GoogleTest)

add_executable(hangman_tests
  drawing_test.cpp
  options_test.cpp
  order_test.cpp
  round_test.cpp
  screen_test.cpp
  sound_test.cpp
  statistics_test.cpp
  unicode_test.cpp
  word_list_test.cpp)
target_link_libraries(hangman_tests PRIVATE hangman_core GTest::gtest_main)
hangman_warnings(hangman_tests)
gtest_discover_tests(hangman_tests)

# These start the finished program and look at what it writes and how it ends.
add_executable(hangman_program_tests program_test.cpp)
target_link_libraries(hangman_program_tests PRIVATE GTest::gtest_main)
target_compile_definitions(hangman_program_tests PRIVATE HANGMAN_PROGRAM="$<TARGET_FILE:hangman>")
add_dependencies(hangman_program_tests hangman)
hangman_warnings(hangman_program_tests)
gtest_discover_tests(hangman_program_tests)

if(HANGMAN_HAS_WINDOW)
  add_test(NAME Window.PlaysOnAVirtualDisplay
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/window_test.sh $<TARGET_FILE:hangman>)
  set_tests_properties(Window.PlaysOnAVirtualDisplay PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
endif()
