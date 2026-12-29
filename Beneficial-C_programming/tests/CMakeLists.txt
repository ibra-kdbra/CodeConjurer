add_executable(unit unit.c)
target_link_libraries(unit PRIVATE c_parts)
add_test(NAME unit COMMAND unit)

# The other tests start the finished command. What is not installed is skipped, "ctest -V" says why.
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
    message(STATUS "Python 3 not found: only the unit tests are available")
    return()
endif()

# add_command_test(NAME COMPILER [CLASS...]) runs a file with tests, or only some of its classes.
function(add_command_test name compiler)
    add_test(NAME ${name}-${compiler}
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/test_${name}.py" ${ARGN})
    set_tests_properties(${name}-${compiler} PROPERTIES
        SKIP_RETURN_CODE 77
        TIMEOUT 300
        ENVIRONMENT "C_PROGRAM=$<TARGET_FILE:c_command>;C_TEST_COMPILER=${compiler};PYTHONDONTWRITEBYTECODE=1")
endfunction()

add_command_test(calls gcc)
add_command_test(calls clang)
add_command_test(calls tcc)
add_command_test(cache gcc)
# What does not depend on the compiler is tested with one of them.
add_command_test(cache clang Rule)
add_command_test(cache tcc Rule)
add_command_test(running gcc)
add_command_test(examples gcc)
add_command_test(examples clang Console Tunes.test_files)
add_command_test(faults gcc)

find_program(SHELLCHECK shellcheck)
if(SHELLCHECK)
    add_test(NAME shellcheck COMMAND "${SHELLCHECK}" "${PROJECT_SOURCE_DIR}/c" "${PROJECT_SOURCE_DIR}/examples/tunes.sh")
else()
    message(STATUS "shellcheck not found: the shell scripts are not checked")
endif()
