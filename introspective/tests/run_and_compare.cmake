# Runs a program and compares its output and its exit status:
#     cmake -D PROGRAM=... -D "ARGUMENTS=..." -D INPUT=file -D EXPECTED=file -D STATUS=1 -P run_and_compare.cmake
# With UPDATE=1 the file with the expected output is written instead.

cmake_policy(VERSION 3.16)

separate_arguments(ARGUMENTS)
if(NOT INPUT)
    set(INPUT /dev/null)
endif()
execute_process(
    COMMAND "${PROGRAM}" ${ARGUMENTS}
    INPUT_FILE "${INPUT}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE output)
if(NOT status STREQUAL STATUS)
    message(FATAL_ERROR "exit status ${status} instead of ${STATUS}, output:\n${output}")
endif()
if(UPDATE)
    file(WRITE "${EXPECTED}" "${output}")
elseif(EXPECTED)
    file(READ "${EXPECTED}" expected)
    if(NOT output STREQUAL expected)
        message(FATAL_ERROR "the output is different:\n${output}\nexpected:\n${expected}")
    endif()
elseif(TEXT)
    string(FIND "${output}" "${TEXT}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "'${TEXT}' is missing in the output:\n${output}")
    endif()
endif()
