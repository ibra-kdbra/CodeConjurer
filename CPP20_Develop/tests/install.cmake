# cmake -DBUILD=... -DSOURCE=... -DWORK=... -DCOMPILER=... -DSTANDARD=... -DPARTS=types,... -P install.cmake
# Installs the project into a new directory with blanks in its name, and uses it from there in every documented way.
cmake_minimum_required(VERSION 3.20)
set(WORK "${WORK}/a place with blanks")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

function(run)
  execute_process(COMMAND ${ARGV} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "This command failed: ${ARGV}\n${output}")
  endif()
endfunction()
# expect_refusal(<expression for the message> <arguments of cmake>...)
function(expect_refusal text)
  execute_process(COMMAND "${CMAKE_COMMAND}" ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(result EQUAL 0 OR NOT output MATCHES "${text}")
    message(FATAL_ERROR "This should have failed with \"${text}\": ${ARGN}\n${output}")
  endif()
endfunction()

run("${CMAKE_COMMAND}" --install "${BUILD}" --prefix "${WORK}/installed")
set(consumer -S "${SOURCE}/tests/consumer" "-DCMAKE_CXX_COMPILER=${COMPILER}" "-DCMAKE_CXX_STANDARD=${STANDARD}" "-DCMAKE_PREFIX_PATH=${WORK}/installed")

message(STATUS "Each part as a component: ${PARTS}")
run("${CMAKE_COMMAND}" ${consumer} -B "${WORK}/components" "-DPARTS=${PARTS}" -DWANTED_VERSION=1.0)
run("${CMAKE_COMMAND}" --build "${WORK}/components")
run("${CMAKE_CTEST_COMMAND}" --test-dir "${WORK}/components")

message(STATUS "All parts, without components")
run("${CMAKE_COMMAND}" ${consumer} -B "${WORK}/all")
run("${CMAKE_COMMAND}" --build "${WORK}/all")
run("${CMAKE_CTEST_COMMAND}" --test-dir "${WORK}/all")

message(STATUS "As a subdirectory")
run("${CMAKE_COMMAND}" ${consumer} -B "${WORK}/subdirectory" "-DKIT_SOURCE=${SOURCE}")
run("${CMAKE_COMMAND}" --build "${WORK}/subdirectory")
run("${CMAKE_CTEST_COMMAND}" --test-dir "${WORK}/subdirectory")

message(STATUS "An unknown part and a version that does not exist")
expect_refusal("kit has no part \"pears\"" ${consumer} -B "${WORK}/unknown" "-DPARTS=types,pears")
expect_refusal("version \"2.0\"" ${consumer} -B "${WORK}/version" -DWANTED_VERSION=2.0)
expect_refusal("version \"1.99\"" ${consumer} -B "${WORK}/newer" -DWANTED_VERSION=1.99)

find_program(PKG_CONFIG NAMES pkg-config pkgconf)
find_program(SHELL sh)
if(PKG_CONFIG AND SHELL)
  message(STATUS "With pkg-config")
  run("${CMAKE_COMMAND}" -E env "PKG_CONFIG_PATH=${WORK}/installed/share/pkgconfig" "${SHELL}" -c
    "eval \"'${COMPILER}' -std=c++${STANDARD} $('${PKG_CONFIG}' --cflags 'kit >= 1.0') '${SOURCE}/tests/consumer/text.cpp' -o '${WORK}/text'\" && '${WORK}/text'")
else()
  message(STATUS "pkg-config was not found, so its file is not tested")
endif()
file(REMOVE_RECURSE "${WORK}")
