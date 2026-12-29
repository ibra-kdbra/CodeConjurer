# Installs the library and builds a program with it:
#   cmake -DSOURCE=... -DBUILD=... -DWORK=... -DCONFIG=... -DCOMPILER=... -DFLAGS=... -P package.cmake
cmake_minimum_required(VERSION 3.16)
file(REMOVE_RECURSE ${WORK})
foreach(command
    "--install;${BUILD};--prefix;${WORK}/prefix;--config;${CONFIG}"
    "-S;${SOURCE}/tests/package;-B;${WORK}/build;-DCMAKE_PREFIX_PATH=${WORK}/prefix;-DCMAKE_CXX_COMPILER=${COMPILER};-DCMAKE_CXX_FLAGS=${FLAGS};-DCMAKE_BUILD_TYPE=${CONFIG}"
    "--build;${WORK}/build;--config;${CONFIG}")
  execute_process(COMMAND ${CMAKE_COMMAND} ${command} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "cmake ${command}\n${output}")
  endif()
endforeach()
execute_process(COMMAND ${WORK}/build/example RESULT_VARIABLE result OUTPUT_VARIABLE output)
if(NOT result EQUAL 0 OR NOT output MATCHES "with the hook: 7")
  message(FATAL_ERROR "The program failed: ${result}\n${output}")
endif()
