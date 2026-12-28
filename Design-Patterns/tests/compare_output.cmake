# cmake -DPROGRAM=... -DARGUMENTS=a,b -DEXPECTED=file -DACTUAL=file [-DPATTERNS_LOOK=name] [-DSTATUS=0] [-DERROR=text]
#       -P compare_output.cmake
#
# Runs the program and compares its standard output byte by byte with the stored text. Works without GoogleTest.

string(REPLACE "," ";" ARGUMENTS "${ARGUMENTS}")
if(NOT DEFINED STATUS)
  set(STATUS 0)
endif()
if(DEFINED PATTERNS_LOOK)
  set(environment ${CMAKE_COMMAND} -E env "PATTERNS_LOOK=${PATTERNS_LOOK}")
else()
  set(environment ${CMAKE_COMMAND} -E env --unset=PATTERNS_LOOK)
endif()

execute_process(COMMAND ${environment} ${PROGRAM} ${ARGUMENTS} OUTPUT_FILE ${ACTUAL} ERROR_VARIABLE message RESULT_VARIABLE result)
if(NOT result STREQUAL STATUS)
  message(FATAL_ERROR "exit status ${result} instead of ${STATUS}\n${message}")
endif()
if(DEFINED ERROR)
  string(FIND "${message}" "${ERROR}" place)
  if(place EQUAL -1)
    message(FATAL_ERROR "\"${ERROR}\" is missing in the message: ${message}")
  endif()
elseif(NOT message STREQUAL "")
  message(FATAL_ERROR "unexpected message: ${message}")
endif()

if(DEFINED EXPECTED)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${EXPECTED} ${ACTUAL} RESULT_VARIABLE different)
  if(different)
    file(READ ${ACTUAL} text)
    message(FATAL_ERROR "the output differs from ${EXPECTED}:\n${text}")
  endif()
endif()
