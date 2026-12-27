cmake_minimum_required(VERSION 3.16...3.28)

project(Tokenizer_tok VERSION 1.0.0 LANGUAGES C
        DESCRIPTION "Tokenizer library driven by language tables, and a highlighter")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(BUILD_SHARED_LIBS "Build tok as a shared library" OFF)
option(TOK_BUILD_FUZZER "Build the libFuzzer target (needs Clang)" OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(CMakePackageConfigHelpers)
include(CTest)
include(GNUInstallDirs)

add_library(tok
  src/languages/c_family.c
  src/languages/javascript.c
  src/languages/languages.c
  src/languages/python.c
  src/list.c
  src/memory.c
  src/output.c
  src/pattern.c
  src/position.c
  src/rules.c
  src/search.c
  src/text.c
  src/tokenize.c)
add_library(tok::tok ALIAS tok)
target_include_directories(tok
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE src)
set_target_properties(tok PROPERTIES
  C_VISIBILITY_PRESET hidden
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR})

add_executable(tok_tool tool/main.c tool/formats.c tool/save.c)
set_target_properties(tok_tool PROPERTIES OUTPUT_NAME tok)
target_link_libraries(tok_tool PRIVATE tok)

add_executable(tok_example examples/rename.c)
target_link_libraries(tok_example PRIVATE tok)
add_executable(tok_example_language examples/new_language.c)
target_link_libraries(tok_example_language PRIVATE tok)

set(tok_targets tok tok_tool tok_example tok_example_language)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(TOK_BUILD_FUZZER)
  add_executable(tok_fuzz fuzz/fuzz_tokenize.c)
  target_link_libraries(tok_fuzz PRIVATE tok)
  target_compile_options(tok PRIVATE -fsanitize=fuzzer-no-link,address,undefined)
  target_compile_options(tok_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
  target_link_options(tok PUBLIC -fsanitize=address,undefined)
  target_link_options(tok_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
  list(APPEND tok_targets tok_fuzz)
endif()

foreach(target IN LISTS tok_targets)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

install(TARGETS tok EXPORT tokTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS tok_tool RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/tok DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT tokTargets NAMESPACE tok::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/tok)
configure_package_config_file(cmake/tokConfig.cmake.in tokConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/tok)
write_basic_package_version_file(tokConfigVersion.cmake
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/tokConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/tokConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/tok)
