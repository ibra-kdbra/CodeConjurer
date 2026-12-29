# Compiles one case of refused.cpp and looks for the text that explains the mistake:
#     cmake -D COMPILER=... -D CASE=5 -D "TEXT=..." -D FLAGS="-std=c++20;-I..." -D SOURCE=refused.cpp -P refused.cmake
# Without TEXT the case has to compile. LONG allows a message of any length.

cmake_policy(VERSION 3.16)

execute_process(
    COMMAND "${COMPILER}" ${FLAGS} -fsyntax-only "-DCASE=${CASE}" "${SOURCE}"
    RESULT_VARIABLE status
    OUTPUT_VARIABLE message
    ERROR_VARIABLE message)

if(NOT TEXT)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "The correct program was refused:\n${message}")
    endif()
    return()
endif()

if(status EQUAL 0)
    message(FATAL_ERROR "The mistake was not noticed, expected: ${TEXT}")
endif()
string(FIND "${message}" "${TEXT}" position)
if(position EQUAL -1)
    message(FATAL_ERROR "The message does not contain '${TEXT}':\n${message}")
endif()
string(REGEX MATCHALL "\n" lines "${message}")
list(LENGTH lines count)
message(STATUS "refused with ${count} lines")
if(NOT LONG AND count GREATER 80)
    message(FATAL_ERROR "The message has ${count} lines:\n${message}")
endif()
