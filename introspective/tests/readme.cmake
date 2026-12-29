# Checks each block of code in README.md. The line before a block says what it is:
#
#     <!-- part of FILE -->       the block stands in this file, word for word
#     <!-- run -->                the lines after "$ " are run, their output has to be the one shown
#     <!-- run with Lua -->       the same, if the example for Lua (or Python) was built
#     <!-- not run: reason -->    nothing is checked
#
#     cmake -D SOURCE=... -D BUILD=... -D WORK=... -D COMPILER=... -D LUA=... -D PYTHON=... -D PYTHON_PROGRAM=...
#           -P readme.cmake

cmake_policy(VERSION 3.16)

# The commands run in a folder that looks like the project with its build directory `build`.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/bin")
foreach(name IN ITEMS include examples)
    file(CREATE_LINK "${SOURCE}/${name}" "${WORK}/${name}" SYMBOLIC)
endforeach()
file(CREATE_LINK "${BUILD}" "${WORK}/build" SYMBOLIC)
file(CREATE_LINK "${COMPILER}" "${WORK}/bin/g++" SYMBOLIC)
if(PYTHON_PROGRAM)
    file(CREATE_LINK "${PYTHON_PROGRAM}" "${WORK}/bin/python3" SYMBOLIC)
endif()

set(problems "")
set(parts 0)
set(runs 0)
set(left_out 0)

# Runs the commands of a block one after the other. The text is cut by hand, because lists of CMake do not keep all
# characters.
function(check_console block)
    set(output "")
    while(NOT block STREQUAL "")
        string(FIND "${block}" "\n" end)
        string(SUBSTRING "${block}" 0 ${end} line)
        math(EXPR end "${end} + 1")
        string(SUBSTRING "${block}" ${end} -1 block)
        if(line MATCHES "^\\$ ")
            string(SUBSTRING "${line}" 2 -1 command)
            string(APPEND output "$ ${command}\n")
            execute_process(
                COMMAND "${CMAKE_COMMAND}" -E env "PATH=${WORK}/bin:$ENV{PATH}" PYTHONDONTWRITEBYTECODE=1
                        sh -c "${command}"
                WORKING_DIRECTORY "${WORK}" OUTPUT_VARIABLE text ERROR_VARIABLE text)
            string(APPEND output "${text}")
        endif()
    endwhile()
    set(output "${output}" PARENT_SCOPE)
endfunction()

file(READ "${SOURCE}/README.md" text)
while(TRUE)
    string(FIND "${text}" "```" start)
    if(start EQUAL -1)
        break()
    endif()
    string(SUBSTRING "${text}" 0 ${start} before)
    string(SUBSTRING "${text}" ${start} -1 text)
    string(FIND "${text}" "\n" start)
    math(EXPR start "${start} + 1")
    string(SUBSTRING "${text}" ${start} -1 text)
    string(FIND "${text}" "```" end)
    string(SUBSTRING "${text}" 0 ${end} block)
    math(EXPR end "${end} + 3")
    string(SUBSTRING "${text}" ${end} -1 text)

    if(before MATCHES "<!-- part of ([A-Za-z0-9_./]+) -->\n$")
        set(file "${CMAKE_MATCH_1}")
        file(READ "${SOURCE}/${file}" content)
        string(FIND "${content}" "${block}" position)
        if(position EQUAL -1)
            string(APPEND problems "This is not a part of ${file}:\n${block}\n")
        endif()
        math(EXPR parts "${parts} + 1")
    elseif(before MATCHES "<!-- run( with ([A-Za-z]+))? -->\n$")
        string(TOUPPER "${CMAKE_MATCH_2}" needed)
        if(needed AND NOT ${needed})
            message(STATUS "left out, ${needed} is missing")
            math(EXPR left_out "${left_out} + 1")
            continue()
        endif()
        check_console("${block}")
        if(NOT output STREQUAL block)
            string(APPEND problems "The README shows:\n${block}\nbut the output is:\n${output}\n")
        endif()
        math(EXPR runs "${runs} + 1")
    elseif(NOT before MATCHES "<!-- not run: [^\n]+ -->\n$")
        string(APPEND problems "Nothing says how to check this block:\n${block}\n")
    endif()
endwhile()

file(REMOVE_RECURSE "${WORK}")
if(problems)
    message(FATAL_ERROR "${problems}")
endif()
if(parts LESS 10 OR runs LESS 4)
    message(FATAL_ERROR "Only ${parts} parts of files and ${runs} runs were found, so this test does not work")
endif()
message(STATUS "${parts} parts of files are right, ${runs} runs have the output shown, ${left_out} were left out")
