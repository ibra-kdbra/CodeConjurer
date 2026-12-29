# Run the program with some arguments, and check its exit code and its output
function(check code expected)
  execute_process(
    COMMAND ${PROGRAM} ${ARGN}
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    RESULT_VARIABLE result
  )
  if (NOT result EQUAL code OR NOT output MATCHES "${expected}")
    message(FATAL_ERROR "chess_perft ${ARGN}\nexit code: ${result}, expected ${code}\n'${expected}' not found in:\n${output}")
  endif()
  set(output "${output}" PARENT_SCOPE)
endfunction()

set(kiwipete "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1")
check(0 "Nodes: 8902\n" 3)
check(0 "Nodes: 97862\n" "${kiwipete}" 3)
check(0 "Nodes: 97862\n" 3 "${kiwipete}")
check(0 "Nodes: 400\n" std 2)
check(0 "e1g1: 43\n.*Nodes: 2039\n" --divide 2 "${kiwipete}")
check(0 "Nodes: 1\n" 0)
check(0 "Usage" --help)
check(1 "depth must be between" 99)
check(1 "depth must be between" -5)
check(1 "Invalid fen" 3 "8/8 w")
check(1 "depth is missing" "${kiwipete}")
check(1 "Unexpected" 3 "${kiwipete}" 4)
# What isn't plain text could control the terminal
string(ASCII 27 escape)
check(1 "Unexpected argument '.\\[2J'" 3 std "${escape}[2J")
if (output MATCHES "${escape}")
  message(FATAL_ERROR "the output contains an escape character:\n${output}")
endif()

# On a full disk the result is lost, and that isn't a success
if (EXISTS /dev/full)
  foreach (arguments "2" "--divide;2" "--help")
    execute_process(COMMAND ${PROGRAM} ${arguments} OUTPUT_FILE /dev/full ERROR_VARIABLE message RESULT_VARIABLE result)
    if (NOT result EQUAL 1 OR NOT message MATCHES "Cannot write the result")
      message(FATAL_ERROR "chess_perft ${arguments} on a full disk\nexit code: ${result}\n${message}")
    endif()
  endforeach()
endif()
