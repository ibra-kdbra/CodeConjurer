# Compiles everything for Windows and runs the tests with Wine:
#   cmake -DSOURCE=... -DBUILD=... -DPROCESSOR=x86_64|i686 -DCTEST=... -P windows.cmake
cmake_minimum_required(VERSION 3.16)
set(arguments "")
if(EXISTS /usr/src/googletest/CMakeLists.txt)  # from the package of the system
  list(APPEND arguments -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/usr/src/googletest)
endif()
execute_process(
  COMMAND ${CMAKE_COMMAND} -S ${SOURCE} -B ${BUILD} -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_TOOLCHAIN_FILE=${SOURCE}/cmake/mingw-${PROCESSOR}.cmake ${arguments}
  RESULT_VARIABLE result)
if(result EQUAL 0)
  execute_process(COMMAND ${CMAKE_COMMAND} --build ${BUILD} RESULT_VARIABLE result)
endif()
if(NOT result EQUAL 0)
  message(FATAL_ERROR "The build for ${PROCESSOR} failed")
endif()

find_program(HOOK_WINE NAMES wine wine64 PATHS /usr/lib/wine)
if(NOT HOOK_WINE)
  message("Compiled only: Wine is not installed")
  return()
endif()
execute_process(
  COMMAND ${CMAKE_COMMAND} -E env --unset=TMPDIR WINEDEBUG=-all WINEPREFIX=${BUILD}/wine ${HOOK_WINE} ${BUILD}/examples/trace.exe
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
# Messages of a Wine without the files for 32-bit programs, not of the program.
if(PROCESSOR STREQUAL i686 AND NOT result EQUAL 0 AND "${output}${errors}" MATCHES "syswow64|could not be started|wine32")
  message("Compiled only: this Wine cannot run 32-bit programs")
  return()
endif()
execute_process(COMMAND ${CTEST} --output-on-failure WORKING_DIRECTORY ${BUILD} RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Tests for ${PROCESSOR} failed")
endif()
