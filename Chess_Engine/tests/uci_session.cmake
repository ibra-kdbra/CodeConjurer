# Send a whole session to the program, as an interface would do, and look for the
# important lines of the answer. "go" stops the search before it, that's why the
# first answers can be about any depth.
execute_process(
  COMMAND ${PROGRAM}
  INPUT_FILE ${INPUT}
  OUTPUT_VARIABLE output
  ERROR_VARIABLE errors
  RESULT_VARIABLE result
  TIMEOUT 60
)
if (NOT result EQUAL 0 OR NOT errors STREQUAL "")
  message(FATAL_ERROR "exit code: ${result}\n${errors}\n${output}")
endif()

foreach (expected
  "id name [^\n]+\n"
  "option name Hash type spin"
  "\nuciok\n"
  "\nreadyok\n"
  "\nbestmove [a-h][1-8][a-h][1-8]"
  "\ninfo string error: invalid fen: white must have exactly one king\n"
  "\nbestmove 0000\n"
  "\ninfo string error: unknown command 'not'"
  "\ninfo depth 4 seldepth [0-9]+ multipv 1 score cp -?[0-9]+ nodes [0-9]+ nps [0-9]+ hashfull [0-9]+ time [0-9]+ pv [a-h][1-8][a-h][1-8][^\n]*\nbestmove [a-h][1-8][a-h][1-8][^\n]*\n$"
)
  if (NOT output MATCHES "${expected}")
    message(FATAL_ERROR "'${expected}' not found in:\n${output}")
  endif()
endforeach()

execute_process(COMMAND ${PROGRAM} bench 3 OUTPUT_VARIABLE output RESULT_VARIABLE result)
if (NOT result EQUAL 0 OR NOT output MATCHES "\nNodes: [0-9]+\n")
  message(FATAL_ERROR "bench failed (${result}):\n${output}")
endif()

foreach (command "bench 0" "bench x" "junk")
  separate_arguments(arguments UNIX_COMMAND "${command}")
  execute_process(COMMAND ${PROGRAM} ${arguments} OUTPUT_VARIABLE output RESULT_VARIABLE result)
  if (NOT result EQUAL 1 OR NOT output MATCHES "info string error")
    message(FATAL_ERROR "chess_uci ${command}: exit code ${result}\n${output}")
  endif()
endforeach()

# On a full disk the answer is lost, and that isn't a success
if (EXISTS /dev/full)
  foreach (arguments "bench;3" "--help")
    execute_process(COMMAND ${PROGRAM} ${arguments} OUTPUT_FILE /dev/full ERROR_VARIABLE message RESULT_VARIABLE result)
    if (NOT result EQUAL 1 OR NOT message MATCHES "cannot write the answer")
      message(FATAL_ERROR "chess_uci ${arguments} on a full disk\nexit code: ${result}\n${message}")
    endif()
  endforeach()
endif()
