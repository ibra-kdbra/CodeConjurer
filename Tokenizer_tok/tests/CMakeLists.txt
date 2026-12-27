# The tests need nothing but the C library. C++ and Python add some more.
include(CheckLanguage)
find_package(Threads REQUIRED)
find_package(Python3 COMPONENTS Interpreter QUIET)

function(tok_add_program name)
  add_executable(${name} ${name}.c)
  target_link_libraries(${name} PRIVATE tok Threads::Threads)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -Wall -Wextra)
  endif()
endfunction()

function(tok_add_test name)
  tok_add_program(${name})
  add_test(NAME ${name} COMMAND ${name} ${ARGN})
  set_tests_properties(${name} PROPERTIES TIMEOUT 300)
endfunction()

tok_add_test(test_header)
tok_add_test(test_tokens)
tok_add_test(test_samples ${CMAKE_CURRENT_SOURCE_DIR}/data)
tok_add_test(test_patterns)
tok_add_test(test_rules)
tok_add_test(test_list)
tok_add_test(test_robust ${CMAKE_CURRENT_SOURCE_DIR}/data)
tok_add_test(test_tool $<TARGET_FILE:tok_tool> ${CMAKE_CURRENT_SOURCE_DIR}/data)

if(CMAKE_NM AND NOT BUILD_SHARED_LIBS)
  add_test(NAME symbols
    COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DLIBRARY=$<TARGET_FILE:tok>
      -P ${CMAKE_CURRENT_SOURCE_DIR}/symbols.cmake)
endif()

check_language(CXX)
if(CMAKE_CXX_COMPILER)
  enable_language(CXX)
  add_executable(test_cxx test_cxx.cpp)
  target_link_libraries(test_cxx PRIVATE tok)
  add_test(NAME test_cxx COMMAND test_cxx)
else()
  message(STATUS "No C++ compiler: the C++ test is skipped")
endif()

if(Python3_Interpreter_FOUND)
  tok_add_program(pattern_tool)
  add_test(NAME python_oracle
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/python_oracle.py
      $<TARGET_FILE:tok_tool> $<TARGET_FILE:pattern_tool>)
  set_tests_properties(python_oracle PROPERTIES TIMEOUT 300)
else()
  message(STATUS "No Python 3: the comparison with its modules is skipped")
endif()

add_test(NAME example_rename COMMAND tok_example)
set_tests_properties(example_rename PROPERTIES
  PASS_REGULAR_EXPRESSION "2 replaced.*consistent")
add_test(NAME example_language COMMAND tok_example_language)
set_tests_properties(example_language PROPERTIES
  PASS_REGULAR_EXPRESSION "0 1:1 keyword.*27 [0-9]+:[0-9]+ ")
