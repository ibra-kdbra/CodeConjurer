cmake_minimum_required(VERSION 3.16...3.28)
project(Hangman VERSION 1.0.0 DESCRIPTION "Word guessing game" LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Type of build" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HANGMAN_WINDOW "Build the window with SFML if it is installed" ON)
option(HANGMAN_FETCH_GTEST "Download GoogleTest for the tests if it is not installed" OFF)

include(CTest)
include(GNUInstallDirs)

function(hangman_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

# The built-in word list and the installed example are the same file.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/words.csv)
file(READ data/words.csv HANGMAN_WORDS_CSV)
configure_file(src/builtin_words.cpp.in builtin_words.cpp @ONLY)

# Everything except the window. It needs nothing but the standard library and POSIX.
add_library(hangman_core STATIC
  src/canvas.cpp
  src/deck.cpp
  src/dice.cpp
  src/gallows.cpp
  src/game_screen.cpp
  src/layout.cpp
  src/letters.cpp
  src/options.cpp
  src/round.cpp
  src/session.cpp
  src/sound.cpp
  src/statistics.cpp
  src/terminal.cpp
  src/unicode.cpp
  src/word_list.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/builtin_words.cpp)
target_include_directories(hangman_core PUBLIC src)
hangman_warnings(hangman_core)

set(HANGMAN_HAS_WINDOW OFF)
if(HANGMAN_WINDOW)
  find_package(SFML 2.5 COMPONENTS graphics window audio system CONFIG QUIET)
  if(SFML_FOUND)
    set(HANGMAN_HAS_WINDOW ON)
    message(STATUS "Hangman: SFML ${SFML_VERSION} found, the window is built")
  elseif("${SFML_CONSIDERED_VERSIONS}" MATCHES "(^|;)3\\.")
    message(STATUS "Hangman: SFML ${SFML_CONSIDERED_VERSIONS} found, but the window needs version 2.5 or 2.6; "
                   "only the terminal version is built")
  else()
    message(STATUS "Hangman: SFML 2.5 or 2.6 not found (Debian, Ubuntu: libsfml-dev); "
                   "only the terminal version is built")
  endif()
else()
  message(STATUS "Hangman: HANGMAN_WINDOW is off, only the terminal version is built")
endif()

add_executable(hangman src/main.cpp)
target_link_libraries(hangman PRIVATE hangman_core)
target_compile_definitions(hangman PRIVATE HANGMAN_VERSION="${PROJECT_VERSION}")
hangman_warnings(hangman)
if(HANGMAN_HAS_WINDOW)
  target_sources(hangman PRIVATE src/window_sfml.cpp)
  target_link_libraries(hangman PRIVATE sfml-graphics sfml-window sfml-audio sfml-system ${CMAKE_DL_LIBS})
else()
  target_sources(hangman PRIVATE src/window_none.cpp)
endif()

install(TARGETS hangman RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/words.csv DESTINATION ${CMAKE_INSTALL_DATADIR}/hangman)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
