# GoogleTest from the system, otherwise a fixed version from its home.
find_package(GTest QUIET)
if(NOT TARGET GTest::gtest_main)
  message(STATUS "GoogleTest is not installed, so it is downloaded")
  include(FetchContent)
  FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)
find_package(Threads REQUIRED)

set(test_targets jsonconverter_tests jsonconverter_memory_tests)
add_executable(jsonconverter_tests
  defect_test.cpp file_test.cpp format_test.cpp limit_test.cpp number_test.cpp path_test.cpp
  read_test.cpp string_test.cpp support.cpp value_test.cpp write_test.cpp)
add_executable(jsonconverter_memory_tests memory_test.cpp)
if(JSONCONVERTER_BUILD_TOOL AND UNIX)
  list(APPEND test_targets jsonconverter_tool_tests)
  add_executable(jsonconverter_tool_tests process.cpp support.cpp tool_test.cpp)
  target_compile_definitions(jsonconverter_tool_tests PRIVATE JSONCONV="$<TARGET_FILE:jsonconv>")
  add_dependencies(jsonconverter_tool_tests jsonconv)
endif()
foreach(target IN LISTS test_targets)
  target_link_libraries(${target} PRIVATE JsonConverter::JsonConverter GTest::gtest_main Threads::Threads)
  jsonconverter_warnings(${target})
  gtest_discover_tests(${target} DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 300)
endforeach()

# ---- Tests that need more than one program

add_test(NAME locale
  COMMAND ${CMAKE_COMMAND} -D PROGRAM=$<TARGET_FILE:jsonconverter_tests> -D WORK=${CMAKE_CURRENT_BINARY_DIR}/locale
          -P ${CMAKE_CURRENT_SOURCE_DIR}/locale.cmake)
set_tests_properties(locale PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED: localedef")

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND UNIX)
  foreach(standard 17 20 23)
    add_test(NAME headers_cxx${standard}
      COMMAND ${CMAKE_COMMAND} -D COMPILER=${CMAKE_CXX_COMPILER} -D INCLUDE=${PROJECT_SOURCE_DIR}/include
              -D STANDARD=${standard} "-DFLAGS=${CMAKE_CXX_FLAGS}" -D WORK=${CMAKE_CURRENT_BINARY_DIR}/headers${standard}
              -P ${CMAKE_CURRENT_SOURCE_DIR}/headers.cmake)
  endforeach()

  foreach(kind static shared)
    string(COMPARE EQUAL ${kind} shared shared)
    set(finished_build "")
    if((shared AND JSONCONVERTER_LIBRARY_TYPE STREQUAL "SHARED_LIBRARY") OR
       (NOT shared AND JSONCONVERTER_LIBRARY_TYPE STREQUAL "STATIC_LIBRARY"))
      if(JSONCONVERTER_INSTALL AND JSONCONVERTER_BUILD_TOOL)
        set(finished_build ${PROJECT_BINARY_DIR})
      endif()
    endif()
    add_test(NAME package_${kind}
      COMMAND ${CMAKE_COMMAND} -D SOURCE=${PROJECT_SOURCE_DIR} -D WORK=${CMAKE_CURRENT_BINARY_DIR}/package_${kind}
              -D SHARED=${shared} -D VERSION=${PROJECT_VERSION} -D GENERATOR=${CMAKE_GENERATOR}
              -D COMPILER=${CMAKE_CXX_COMPILER} "-DFLAGS=${CMAKE_CXX_FLAGS}" -D BUILD=${finished_build}
              -P ${CMAKE_CURRENT_SOURCE_DIR}/package.cmake)
    set_tests_properties(package_${kind} PROPERTIES TIMEOUT 600)
  endforeach()
endif()

find_program(JSONCONVERTER_PYTHON python3)
if(JSONCONVERTER_PYTHON)
  add_executable(referee_program referee_program.cpp)
  target_link_libraries(referee_program PRIVATE JsonConverter::JsonConverter)
  jsonconverter_warnings(referee_program)
  add_test(NAME referee COMMAND ${JSONCONVERTER_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/referee.py $<TARGET_FILE:referee_program>)
else()
  message(STATUS "python3 was not found, so the comparison with its json module is left out")
endif()

include(readme.cmake)
if(JSONCONVERTER_BUILD_TOOL AND UNIX)
  add_executable(readme_test process.cpp readme_test.cpp support.cpp)
  target_compile_definitions(readme_test PRIVATE JSONCONV="$<TARGET_FILE:jsonconv>" README="${PROJECT_SOURCE_DIR}/README.md")
  target_link_libraries(readme_test PRIVATE JsonConverter::JsonConverter GTest::gtest_main)
  add_dependencies(readme_test jsonconv)
  jsonconverter_warnings(readme_test)
  add_test(NAME readme_shell COMMAND readme_test)
endif()

if(JSONCONVERTER_BUILD_FUZZER)
  # The library is compiled once more for it: only code compiled with this option shows libFuzzer
  # which input leads to new places.
  get_target_property(library_sources JsonConverter SOURCES)
  list(TRANSFORM library_sources PREPEND "${PROJECT_SOURCE_DIR}/")
  add_executable(fuzz_read fuzz_read.cpp ${library_sources})
  target_include_directories(fuzz_read PRIVATE ${PROJECT_SOURCE_DIR}/include)
  target_compile_features(fuzz_read PRIVATE cxx_std_17)
  target_compile_definitions(fuzz_read PRIVATE JSONCONVERTER_STATIC JSONCONVERTER_VERSION="${PROJECT_VERSION}")
  target_compile_options(fuzz_read PRIVATE -fsanitize=fuzzer)
  target_link_options(fuzz_read PRIVATE -fsanitize=fuzzer)
  jsonconverter_warnings(fuzz_read)
endif()
