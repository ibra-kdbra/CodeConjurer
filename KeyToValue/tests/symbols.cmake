# Every global symbol of the static library must start with "k2v_".
# usage: cmake -DNM=nm -DLIBRARY=libk2v.a -P symbols.cmake
execute_process(COMMAND ${NM} -g --defined-only ${LIBRARY}
  OUTPUT_VARIABLE symbols RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "nm failed")
endif()
string(REGEX MATCHALL "[0-9a-fA-F]+ [A-Z] [^\n]+" symbols "${symbols}")
set(own 0)
foreach(symbol IN LISTS symbols)
  string(REGEX REPLACE "^[0-9a-fA-F]+ [A-Z] " "" name "${symbol}")
  if(name MATCHES "^_?k2v_")
    math(EXPR own "${own} + 1")
  elseif(NOT name MATCHES "^_")  # names of the compiler, such as those of sanitizers
    message(SEND_ERROR "symbol without prefix: ${name}")
  endif()
endforeach()
if(own EQUAL 0)
  message(FATAL_ERROR "no symbols found")
endif()
