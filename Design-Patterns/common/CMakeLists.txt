# What the program and all examples share. Included by the project or by a category that is built alone.
add_library(patterns_common
  cli.cpp
  geometry.cpp
  lesson.cpp
  options.cpp
  text.cpp
  trace.cpp
)
target_include_directories(patterns_common PUBLIC ${PATTERNS_ROOT})
target_compile_features(patterns_common PUBLIC cxx_std_17)
patterns_warnings(patterns_common)

patterns_unit_tests(common_tests
  LIBRARIES patterns_common
  SOURCES tests/cli_test.cpp tests/geometry_test.cpp tests/options_test.cpp tests/text_test.cpp tests/trace_test.cpp
)
