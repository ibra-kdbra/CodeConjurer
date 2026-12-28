# Installs the project into an empty folder, runs the installed program and builds a project of its own with
# the installed package.

function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${ARGN}\nfailed with ${result}:\n${output}")
  endif()
  set(output "${output}" PARENT_SCOPE)
endfunction()

unset(ENV{DESTDIR})
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK}/build)
run(${CMAKE_COMMAND} -DCMAKE_INSTALL_PREFIX=${WORK}/installed -DCMAKE_INSTALL_CONFIG_NAME=${CONFIG}
  -P ${BUILD}/cmake_install.cmake)

file(STRINGS ${EXPECTED} expected)
execute_process(COMMAND ${WORK}/installed/bin/patterns list OUTPUT_FILE ${WORK}/list.txt RESULT_VARIABLE result)
if(result EQUAL 0)
  file(STRINGS ${WORK}/list.txt actual)
endif()
if(NOT result EQUAL 0 OR NOT actual STREQUAL expected)
  message(FATAL_ERROR "the installed program does not work: ${result}")
endif()

run(${CMAKE_COMMAND} -S ${SOURCE} -B ${WORK}/build -G ${GENERATOR} -DCMAKE_CXX_COMPILER=${COMPILER}
  -DCMAKE_CXX_FLAGS=${FLAGS} -DCMAKE_BUILD_TYPE=${CONFIG} -DCMAKE_PREFIX_PATH=${WORK}/installed)
run(${CMAKE_COMMAND} --build ${WORK}/build --config ${CONFIG})
find_program(USER_PROGRAM user_program PATHS ${WORK}/build ${WORK}/build/${CONFIG} NO_DEFAULT_PATH)
run(${USER_PROGRAM})
if(NOT output STREQUAL "4 calls, 2 objects\n")
  message(FATAL_ERROR "unexpected output of the project that uses the package: ${output}")
endif()
