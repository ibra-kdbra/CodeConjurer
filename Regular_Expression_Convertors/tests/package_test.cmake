# Usage: cmake -DBUILD=... -DSOURCE=... -DCONFIG=... -DWORK=... -DCONSUMER=... -DCOMPILER=... -DFLAGS=... -DGENERATOR=...
#   -P package_test.cmake

function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${ARGN}: ${result}\n${output}")
  endif()
endfunction()

if(NOT CONFIG)
  set(CONFIG Release)
endif()
file(REMOVE_RECURSE "${WORK}")
run("${CMAKE_COMMAND}" --install "${BUILD}" --config "${CONFIG}" --prefix "${WORK}/installed")
run("${CMAKE_COMMAND}" -S "${CONSUMER}" -B "${WORK}/build" -G "${GENERATOR}" "-DCMAKE_BUILD_TYPE=${CONFIG}"
  "-DCMAKE_CXX_COMPILER=${COMPILER}" "-DCMAKE_CXX_FLAGS=${FLAGS}" "-DCMAKE_PREFIX_PATH=${WORK}/installed")
run("${CMAKE_COMMAND}" --build "${WORK}/build" --config "${CONFIG}")
find_program(consumer NAMES consumer PATHS "${WORK}/build" "${WORK}/build/${CONFIG}" NO_DEFAULT_PATH)
run("${consumer}")

# The installed program has to start from its new place, also with a shared library.
find_program(installed NAMES regauto PATHS "${WORK}/installed/bin" NO_DEFAULT_PATH)
if(installed)
  run("${installed}" match "p*" "pp")
endif()

run("${CMAKE_COMMAND}" -S "${CONSUMER}" -B "${WORK}/embedded" -G "${GENERATOR}" "-DEMBED=${SOURCE}"
  "-DCMAKE_BUILD_TYPE=" "-DCMAKE_CXX_COMPILER=${COMPILER}" "-DCMAKE_CXX_FLAGS=${FLAGS}")
