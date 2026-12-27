# Runs the locale tests with a locale that has a decimal comma. If localedef and its sources are
# installed, the locale is made in the build directory, so the system does not need to have it.
#   cmake -D PROGRAM=<test program> -D WORK=<directory> -P locale.cmake
find_program(LOCALEDEF localedef)
if(NOT LOCALEDEF)
  message("SKIPPED: localedef was not found")
  return()
endif()
file(MAKE_DIRECTORY ${WORK})
execute_process(COMMAND ${LOCALEDEF} -i de_DE -f UTF-8 ${WORK}/de_DE.UTF-8 OUTPUT_VARIABLE output ERROR_VARIABLE output)
if(NOT EXISTS ${WORK}/de_DE.UTF-8/LC_NUMERIC)
  message("SKIPPED: localedef cannot make de_DE: ${output}")
  return()
endif()
set(ENV{LOCPATH} ${WORK})
# The C library itself loses a few bytes for LOCPATH, which LeakSanitizer would report. The tests
# also run without a locale, and then leaks are looked for.
set(ENV{ASAN_OPTIONS} "$ENV{ASAN_OPTIONS}:detect_leaks=0")
execute_process(COMMAND ${PROGRAM} --gtest_filter=Locale.*:Numbers.*:KnownDefects.D20* OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE status)
message("${output}")
if(NOT status EQUAL 0 OR output MATCHES "SKIPPED")
  message(FATAL_ERROR "the tests failed or did not use the locale")
endif()
