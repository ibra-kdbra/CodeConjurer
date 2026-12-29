# The tests need GoogleTest, for example the package libgtest-dev. Nothing is downloaded.
find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(STATUS "kit: GoogleTest was not found, so there are no tests (Debian and Ubuntu: libgtest-dev)")
  return()
endif()
find_package(Threads REQUIRED)

add_library(kit_test_options INTERFACE)
target_link_libraries(kit_test_options INTERFACE kit::kit GTest::gtest_main Threads::Threads)
target_include_directories(kit_test_options INTERFACE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(kit_test_options INTERFACE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)

# kit_test(<name> <libraries>...): tests/<name>.cpp becomes a program, which is one test for ctest.
function(kit_test name)
  add_executable(test_${name} ${name}.cpp)
  target_link_libraries(test_${name} PRIVATE kit_test_options ${ARGN})
  add_test(NAME ${name} COMMAND test_${name} --gtest_brief=1)
  set_tests_properties(${name} PROPERTIES TIMEOUT 600)
endfunction()

kit_test(types)
kit_test(arrays)
kit_test(sorted)
kit_test(generators)
kit_test(texts)
kit_test(strong_types)
kit_test(enums)
kit_test(tuples)
kit_test(optionals)
kit_test(variants)
kit_test(records)
kit_test(serialization)
kit_test(hostile_data)
kit_test(signals)
kit_test(contracts)
kit_test(large_sizes)
kit_test(pitfalls)
if(TARGET fmt::fmt)
  kit_test(fmt_output kit::fmt)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC 13 gives this warning with -O2 for code of {fmt} 9.1.
    target_compile_options(test_fmt_output PRIVATE -Wno-array-bounds)
  endif()
endif()

# An enumeration with 1000 enumerators. Their values are in no order: 7919 is prime, so all of them are different.
set(enumerators "")
foreach(i RANGE 999)
  math(EXPR value "${i} * 7919 % 100003 - 50000")
  string(APPEND enumerators "\\\n    Number${i} = ${value},")
endforeach()
file(CONFIGURE OUTPUT thousand.hpp CONTENT "KIT_ENUM(Thousand, int, @enumerators@);\n" @ONLY)

# ---- headers: each of them alone and twice; all together in two files of one program, once after macros of system headers ----

file(GLOB headers CONFIGURE_DEPENDS RELATIVE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/include/kit/*.hpp")
if(NOT TARGET fmt::fmt)
  list(REMOVE_ITEM headers kit/fmt.hpp)
endif()
set(alone "")
set(all "")
foreach(header IN LISTS headers)
  get_filename_component(name "${header}" NAME_WE)
  file(CONFIGURE OUTPUT alone/${name}.cpp CONTENT "#include <@header@>\n#include <@header@>\n" @ONLY)
  list(APPEND alone "${CMAKE_CURRENT_BINARY_DIR}/alone/${name}.cpp")
  string(APPEND all "#include <${header}>\n")
endforeach()
file(CONFIGURE OUTPUT all_headers.hpp CONTENT "@all@" @ONLY)
add_library(headers_alone OBJECT ${alone})
target_link_libraries(headers_alone PRIVATE kit_test_options $<TARGET_NAME_IF_EXISTS:fmt::fmt>)
add_executable(test_headers after_macros.cpp two_files.cpp)
target_link_libraries(test_headers PRIVATE kit_test_options $<TARGET_NAME_IF_EXISTS:fmt::fmt>)
add_test(NAME headers COMMAND test_headers)

# ---- tests that run the compiler ----

set(standard ${CMAKE_CXX_STANDARD})
if(NOT standard)
  set(standard 20)
endif()
add_test(NAME refused COMMAND "${CMAKE_COMMAND}" "-DCOMPILER=${CMAKE_CXX_COMPILER}" -DSTANDARD=${standard}
  "-DINCLUDE=${PROJECT_SOURCE_DIR}/include" "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/refused.cpp" -P "${CMAKE_CURRENT_SOURCE_DIR}/refused.cmake")
if(KIT_INSTALL)
  set(parts ${KIT_PARTS})
  if(TARGET fmt::fmt)
    list(APPEND parts fmt)
  endif()
  string(REPLACE ";" "," parts "${parts}")
  add_test(NAME installation COMMAND "${CMAKE_COMMAND}" "-DBUILD=${PROJECT_BINARY_DIR}" "-DSOURCE=${PROJECT_SOURCE_DIR}"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/installation" "-DCOMPILER=${CMAKE_CXX_COMPILER}" -DSTANDARD=${standard} "-DPARTS=${parts}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/install.cmake")
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  add_test(NAME readme COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/readme.py" "${PROJECT_SOURCE_DIR}/README.md" "${CMAKE_CXX_COMPILER}"
    ${standard} "${PROJECT_SOURCE_DIR}/include")
  add_test(NAME compile_time_tool COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/compile_time.py" --compiler "${CMAKE_CXX_COMPILER}"
    --sizes 10 --repeat 1)
else()
  message(STATUS "kit: Python 3 was not found, so the examples of the README are not tested")
endif()
