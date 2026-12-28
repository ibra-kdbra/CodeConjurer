# Tests of the finished program and of the project as a whole. The unit tests are next to the code.

# --- Outputs, compared byte by byte with the stored texts ---
test_pattern_outputs(behavioral
  chain_of_responsibility command interpreter iterator mediator memento observer state strategy template_method visitor)
test_pattern_outputs(creational abstract_factory builder factory_method prototype singleton)
test_pattern_outputs(structural adapter bridge composite decorator facade flyweight proxy)

# program_test(NAME ARGUMENTS "a,b" [STATUS n] [ERROR text] [PATTERNS_LOOK value] [EXPECTED file])
function(program_test name)
  cmake_parse_arguments(P "" "ARGUMENTS;STATUS;ERROR;PATTERNS_LOOK;EXPECTED" "" ${ARGN})
  set(settings -DPROGRAM=$<TARGET_FILE:patterns> "-DARGUMENTS=${P_ARGUMENTS}"
    -DACTUAL=${CMAKE_CURRENT_BINARY_DIR}/${name}.actual.txt)
  foreach(setting STATUS ERROR PATTERNS_LOOK EXPECTED)
    if(setting IN_LIST ARGN)  # not DEFINED, which would not see an empty value
      list(APPEND settings "-D${setting}=${P_${setting}}")
    endif()
  endforeach()
  add_test(NAME program.${name} COMMAND ${CMAKE_COMMAND} ${settings}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/compare_output.cmake)
  set_tests_properties(program.${name} PROPERTIES TIMEOUT 60)
endfunction()

program_test(run_all ARGUMENTS "run,--all" EXPECTED ${CMAKE_CURRENT_SOURCE_DIR}/expected/run_all.txt)
program_test(run_all_again ARGUMENTS "run,--all" EXPECTED ${CMAKE_CURRENT_SOURCE_DIR}/expected/run_all.txt)
program_test(unknown_command ARGUMENTS "walk" STATUS 2 ERROR "unknown command")
program_test(unknown_pattern ARGUMENTS "run,obsever" STATUS 2 ERROR "did you mean observer")
program_test(wrong_input ARGUMENTS "run,facade,--data,north" STATUS 1 ERROR "line 1: a comma")

# The choice of the singleton happens once in each process, so each case needs a process of its own.
set(expected ${CMAKE_CURRENT_SOURCE_DIR}/expected)
program_test(singleton_loud ARGUMENTS "run,singleton" PATTERNS_LOOK loud EXPECTED ${expected}/singleton_loud.txt)
program_test(singleton_quiet ARGUMENTS "run,singleton" PATTERNS_LOOK quiet EXPECTED ${expected}/singleton_quiet.txt)
program_test(singleton_empty ARGUMENTS "run,singleton" PATTERNS_LOOK ""
  EXPECTED ${PATTERNS_ROOT}/creational/expected/singleton.txt)
program_test(singleton_unknown ARGUMENTS "run,singleton" PATTERNS_LOOK green STATUS 1 ERROR "known are loud, plain, quiet")

# --- Output that cannot be written ---
if(UNIX)
  add_test(NAME program.closed_output COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/closed_output.sh $<TARGET_FILE:patterns>)
  set_tests_properties(program.closed_output PROPERTIES TIMEOUT 60)
endif()

# --- The READMEs ---
test_readme(project ${PATTERNS_ROOT}/README.md)
test_readme(kit ${PATTERNS_ROOT}/kit/README.md)
test_readme(behavioral ${PATTERNS_ROOT}/behavioral/README.md)
test_readme(creational ${PATTERNS_ROOT}/creational/README.md)
test_readme(structural ${PATTERNS_ROOT}/structural/README.md)

# --- Headers: each one alone and twice, and all of them in two source files of one program ---
file(GLOB_RECURSE headers RELATIVE ${PATTERNS_ROOT} CONFIGURE_DEPENDS
  ${PATTERNS_ROOT}/common/*.hpp ${PATTERNS_ROOT}/kit/include/*.hpp
  ${PATTERNS_ROOT}/behavioral/*.hpp ${PATTERNS_ROOT}/creational/*.hpp ${PATTERNS_ROOT}/structural/*.hpp)
set(all_headers "")
set(header_sources "")
foreach(header IN LISTS headers)
  string(MAKE_C_IDENTIFIER ${header} name)
  set(file ${CMAKE_CURRENT_BINARY_DIR}/headers/${name}.cpp)
  file(GENERATE OUTPUT ${file} CONTENT "#include \"${header}\"\n#include \"${header}\"\n")
  list(APPEND header_sources ${file})
  string(PREPEND all_headers "#include \"${header}\"\n")  # the opposite order, for a change
endforeach()
foreach(part one two)
  file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/headers/all_${part}.cpp
    CONTENT "${all_headers}\nint part_${part}() { return 0; }\n")
  list(APPEND header_sources ${CMAKE_CURRENT_BINARY_DIR}/headers/all_${part}.cpp)
endforeach()
add_executable(header_check header_check.cpp ${header_sources})
target_link_libraries(header_check PRIVATE patterns_behavioral patterns_creational patterns_structural patternkit)
patterns_warnings(header_check)
add_test(NAME project.headers COMMAND header_check)

# --- Mistakes that the compiler has to find ---
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  foreach(mistake none second_singleton copied_singleton forgotten_shape forgotten_variant sliced_wagon moved_argument)
    add_test(NAME compiler.${mistake}
      COMMAND ${CMAKE_CXX_COMPILER} -std=c++17 -fsyntax-only -I${PATTERNS_ROOT} -I${PATTERNS_ROOT}/kit/include
        -DMISTAKE_${mistake} ${CMAKE_CURRENT_SOURCE_DIR}/compiler_errors.cpp)
    set_tests_properties(compiler.${mistake} PROPERTIES TIMEOUT 60)
    if(NOT mistake STREQUAL none)
      set_tests_properties(compiler.${mistake} PROPERTIES WILL_FAIL ON)
    endif()
  endforeach()
endif()

# --- Installation, and a project of its own that uses the installed building blocks ---
add_test(NAME project.package
  COMMAND ${CMAKE_COMMAND}
    -DBUILD=${PROJECT_BINARY_DIR}
    -DCONFIG=$<CONFIG>
    -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/package
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/package
    -DGENERATOR=${CMAKE_GENERATOR}
    -DCOMPILER=${CMAKE_CXX_COMPILER}
    "-DFLAGS=${CMAKE_CXX_FLAGS}"
    -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/expected/list.txt
    -P ${CMAKE_CURRENT_SOURCE_DIR}/package.cmake)
set_tests_properties(project.package PROPERTIES TIMEOUT 120)

# --- The command line and hostile input, in one process ---
patterns_unit_tests(program_tests
  LIBRARIES patterns_behavioral patterns_creational patterns_structural
  SOURCES program_test.cpp)
if(TARGET program_tests)
  target_include_directories(program_tests PRIVATE ${PROJECT_BINARY_DIR}/generated)
endif()
