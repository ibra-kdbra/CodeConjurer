# The tests need nothing but the C library. C++ and Python add one test each.
include(CheckLanguage)
find_package(Threads REQUIRED)
find_package(Python3 COMPONENTS Interpreter QUIET)

function(k2v_add_test name)
  add_executable(${name} ${name}.c)
  target_link_libraries(${name} PRIVATE k2v Threads::Threads)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME ${name} COMMAND ${name} ${ARGN})
  set_tests_properties(${name} PROPERTIES TIMEOUT 300)
endfunction()

k2v_add_test(test_header)
k2v_add_test(test_load)
k2v_add_test(test_values)
k2v_add_test(test_edit)
k2v_add_test(test_robust)
k2v_add_test(test_tool $<TARGET_FILE:k2v_tool>)

if(CMAKE_NM AND NOT BUILD_SHARED_LIBS)
  add_test(NAME symbols
    COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DLIBRARY=$<TARGET_FILE:k2v>
      -P ${CMAKE_CURRENT_SOURCE_DIR}/symbols.cmake)
endif()

check_language(CXX)
if(CMAKE_CXX_COMPILER)
  enable_language(CXX)
  add_executable(test_cxx test_cxx.cpp)
  target_link_libraries(test_cxx PRIVATE k2v)
  add_test(NAME test_cxx COMMAND test_cxx)
else()
  message(STATUS "No C++ compiler: the C++ test is skipped")
endif()

if(Python3_Interpreter_FOUND)
  add_test(NAME grammar_oracle
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/grammar_oracle.py
      $<TARGET_FILE:k2v_tool>)
  set_tests_properties(grammar_oracle PROPERTIES TIMEOUT 300)
else()
  message(STATUS "No Python 3: the grammar comparison is skipped")
endif()

add_test(NAME example COMMAND k2v_example ${PROJECT_SOURCE_DIR}/examples/server.k2v)
set_tests_properties(example PROPERTIES
  PASS_REGULAR_EXPRESSION "demo server on port 8080, timeout 2.5 s, verbose.*port = \"8081\"")
