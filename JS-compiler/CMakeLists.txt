cmake_minimum_required(VERSION 3.16...3.28)
project(jsteps VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(CTest)
include(GNUInstallDirs)
find_package(Threads REQUIRED)

# Everything but the command line. Has no main() and knows no terminal.
add_library(jsteps_core STATIC
  src/base/budget.cpp
  src/base/native_stack.cpp
  src/base/numbers.cpp
  src/base/output.cpp
  src/base/quote.cpp
  src/base/source.cpp
  src/base/unicode.cpp
  src/syntax/describe.cpp
  src/syntax/lexer.cpp
  src/syntax/parser.cpp
  src/syntax/scopes.cpp
  src/syntax/token_text.cpp
  src/syntax/tree_json.cpp
  src/syntax/tree_text.cpp
  src/runtime/convert.cpp
  src/runtime/display.cpp
  src/runtime/heap.cpp
  src/runtime/json.cpp
  src/runtime/library.cpp
  src/runtime/library_arrays.cpp
  src/runtime/library_numbers.cpp
  src/runtime/library_objects.cpp
  src/runtime/library_strings.cpp
  src/runtime/object.cpp
  src/runtime/operators.cpp
  src/runtime/properties.cpp
  src/runtime/runtime.cpp
  src/runtime/string.cpp
  src/runtime/text_builder.cpp
  src/interpreter/interpreter.cpp
  src/bytecode/assembler.cpp
  src/bytecode/binary.cpp
  src/bytecode/check.cpp
  src/bytecode/compiler.cpp
  src/bytecode/program.cpp
  src/bytecode/text.cpp
  src/vm/machine.cpp
  src/run/run.cpp)
target_include_directories(jsteps_core PUBLIC src)
target_link_libraries(jsteps_core PUBLIC Threads::Threads)

add_executable(jsteps
  src/app/bench.cpp
  src/app/command_line.cpp
  src/app/files.cpp
  src/app/main.cpp)
target_link_libraries(jsteps PRIVATE jsteps_core)
target_compile_definitions(jsteps PRIVATE JSTEPS_VERSION="${PROJECT_VERSION}")

foreach(target jsteps_core jsteps)
  target_compile_features(${target} PUBLIC cxx_std_17)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

install(TARGETS jsteps RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
install(DIRECTORY docs examples DESTINATION ${CMAKE_INSTALL_DOCDIR})

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
