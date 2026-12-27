# The match script must end with a message when it can't play, instead of waiting forever
function(check code expected)
  execute_process(
    COMMAND ${PYTHON} ${SCRIPT} ${PROGRAM} ${ARGN}
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    RESULT_VARIABLE result
    TIMEOUT 20
  )
  if (NOT result STREQUAL code OR NOT output MATCHES "${expected}" OR output MATCHES "Traceback")
    message(FATAL_ERROR "match.py ${ARGN}\nexit code: ${result}, expected ${code}\n'${expected}' not found in:\n${output}")
  endif()
endfunction()

check(2 "expected SECONDS.INCREMENT" ${PROGRAM} --tc fast)
check(2 "expected SECONDS.INCREMENT" ${PROGRAM} --tc=-1+0)
check(2 "expected a positive number" ${PROGRAM} --games 0)
check(2 "expected a positive number" ${PROGRAM} --jobs 0)
check(2 "expected NAME=VALUE" ${PROGRAM} --option Hash)
check(1 "can't be played: .*Bogus" ${PROGRAM} --games 2 --option Bogus=1)
check(1 "can't be played: .*Bogus" ${PROGRAM} --games 2 --opponent-option Bogus=1)
check(1 "can't be played" ./no-such-engine --games 1)
check(0 "2 games at 0.2.0: .*Games lost on time.*Mean time of a move: [0-9]+ ms" ${PROGRAM} --games 2 --tc 0.2 --option "Move Overhead=10")
