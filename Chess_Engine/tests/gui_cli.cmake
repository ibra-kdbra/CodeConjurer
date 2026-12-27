# Run the program with some arguments and without any screen: it must always end
# with a message. A crash gives a text instead of an exit code.
unset(ENV{DISPLAY})
unset(ENV{WAYLAND_DISPLAY})
function(check code expected)
  execute_process(
    COMMAND ${PROGRAM} ${ARGN}
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    RESULT_VARIABLE result
    TIMEOUT 20
  )
  if (NOT result STREQUAL code OR NOT output MATCHES "${expected}")
    message(FATAL_ERROR "chess_gui ${ARGN}\nexit code: ${result}, expected ${code}\n'${expected}' not found in:\n${output}")
  endif()
endfunction()

check(0 "Usage" --help)
check(1 "Can't open a window")
check(1 "Can't open a window" --black --no-sound --time 200)
check(1 "Invalid fen" --fen junk)
check(1 "Invalid time" --time 5)
check(1 "Unexpected" --time)
check(1 "Unexpected" junk)
