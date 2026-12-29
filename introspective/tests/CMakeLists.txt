find_package(GTest QUIET)
if(NOT GTest_FOUND)
    message(STATUS "GoogleTest is not installed, it is downloaded")
    include(FetchContent)
    set(INSTALL_GTEST OFF CACHE INTERNAL "")
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
        URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
    FetchContent_MakeAvailable(googletest)
    if(NOT TARGET GTest::gtest_main)
        add_library(GTest::gtest_main ALIAS gtest_main)
    endif()
endif()

set(cxx "${CMAKE_CXX_COMPILER}")
set(work "${CMAKE_CURRENT_BINARY_DIR}")
set(examples "${CMAKE_CURRENT_SOURCE_DIR}/../examples")

# For a test whose package is missing. It appears as skipped, with a message.
function(add_skipped_test name message)
    add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}" -E echo "skipped: ${message}")
    set_tests_properties(${name} PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: ")
endfunction()

string(FIND "${CMAKE_CXX_FLAGS}" "-fsanitize" has_sanitizer)
if(has_sanitizer EQUAL -1)
    set(has_sanitizer OFF)
else()
    set(has_sanitizer ON)
endif()

# ----- unit tests

add_custom_command(OUTPUT many_members_test.cpp
    COMMAND "${CMAKE_COMMAND}" -D "OUTPUT=${work}/many_members_test.cpp"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/many_members.cmake"
    DEPENDS many_members.cmake VERBATIM)

add_executable(introspective_tests
    declarations_test.cpp
    description_test.cpp
    inheritance_test.cpp
    inspector_test.cpp
    json_test.cpp
    questions_test.cpp
    readme_test.cpp
    wrappers_test.cpp
    "${work}/many_members_test.cpp")
target_link_libraries(introspective_tests PRIVATE introspective::introspective introspective_warnings GTest::gtest_main)
target_include_directories(introspective_tests PRIVATE "${examples}")
add_test(NAME unit COMMAND introspective_tests)

if(LUA_FOUND)
    find_package(Threads REQUIRED)
    add_executable(introspective_lua_tests lua_test.cpp readme_lua_test.cpp)
    target_include_directories(introspective_lua_tests SYSTEM PRIVATE ${LUA_INCLUDE_DIR})
    target_link_libraries(introspective_lua_tests PRIVATE introspective::introspective introspective_warnings
        GTest::gtest_main Threads::Threads ${LUA_LIBRARIES})
    add_test(NAME lua COMMAND introspective_lua_tests)
else()
    add_skipped_test(lua "Lua 5.4 is missing, package liblua5.4-dev")
endif()

add_executable(introspective_no_exceptions no_exceptions.cpp)
target_compile_options(introspective_no_exceptions PRIVATE -fno-exceptions)
target_link_libraries(introspective_no_exceptions PRIVATE introspective::introspective introspective_warnings)
add_test(NAME no_exceptions COMMAND introspective_no_exceptions)

# ----- one class in several files and in a shared library, also with link time optimisation

include(CheckIPOSupported)
check_ipo_supported(RESULT has_lto OUTPUT ignored LANGUAGES CXX)
if(has_sanitizer AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(has_lto OFF)  # its address sanitizer calls every inline variable an error that a library has as well
endif()
foreach(kind IN ITEMS several several_lto)
    if(kind STREQUAL several_lto AND NOT has_lto)
        add_skipped_test(several_files_lto "this compiler with these options has no link time optimisation")
        continue()
    endif()
    add_library(introspective_${kind}_library SHARED several/library.cpp)
    add_executable(introspective_${kind} several/main.cpp several/other.cpp)
    target_link_libraries(introspective_${kind} PRIVATE introspective_${kind}_library)
    foreach(target IN ITEMS introspective_${kind}_library introspective_${kind})
        target_link_libraries(${target} PRIVATE introspective::introspective introspective_warnings)
        if(kind STREQUAL several_lto)
            set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
        endif()
    endforeach()
endforeach()
add_test(NAME several_files COMMAND introspective_several)
if(has_lto)
    add_test(NAME several_files_lto COMMAND introspective_several_lto)
endif()

# ----- tests that call the compiler

set(standard 20)
if(CMAKE_CXX_STANDARD GREATER 20)
    set(standard ${CMAKE_CXX_STANDARD})
endif()
set(flags "-std=c++${standard}" "-I${PROJECT_SOURCE_DIR}/include")
if(LUA_FOUND)
    list(APPEND flags -isystem "${LUA_INCLUDE_DIR}")
endif()

# The cases stand in the source file, each with the text that has to appear.
file(STRINGS refused.cpp cases REGEX "^#(el)?if CASE == [0-9]+ ")
list(INSERT cases 0 "correct")
foreach(case IN LISTS cases)
    set(number 0)
    set(text "")
    set(long OFF)
    if(case MATCHES "CASE == ([0-9]+)  // refused( .long.)?: (.*)$")
        set(number ${CMAKE_MATCH_1})
        set(text "${CMAKE_MATCH_3}")
        if(CMAKE_MATCH_2)
            set(long ON)
        endif()
    elseif(NOT case STREQUAL "correct")
        message(FATAL_ERROR "refused.cpp: this line has no text: ${case}")
    endif()
    if(number GREATER_EQUAL 100 AND NOT LUA_FOUND)
        add_skipped_test(refused_${number} "Lua 5.4 is missing, package liblua5.4-dev")
    else()
        add_test(NAME refused_${number} COMMAND "${CMAKE_COMMAND}"
            -D "COMPILER=${cxx}" -D CASE=${number} -D "TEXT=${text}" -D LONG=${long} -D "FLAGS=${flags}"
            -D "SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/refused.cpp" -P "${CMAKE_CURRENT_SOURCE_DIR}/refused.cmake")
    endif()
endforeach()
add_test(NAME refused_old_standard COMMAND "${CMAKE_COMMAND}"
    -D "COMPILER=${cxx}" -D CASE=0 -D "TEXT=introspective needs C++20 or newer" -D "FLAGS=${flags};-std=c++17"
    -D "SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/refused.cpp" -P "${CMAKE_CURRENT_SOURCE_DIR}/refused.cmake")

if(LUA_FOUND)
    add_test(NAME lua_warnings COMMAND "${cxx}" ${flags} -Wall -Wextra -Wpedantic -Werror -fsyntax-only
        "${CMAKE_CURRENT_SOURCE_DIR}/lua_warnings.cpp")
else()
    add_skipped_test(lua_warnings "Lua 5.4 is missing, package liblua5.4-dev")
endif()

add_test(NAME macros COMMAND "${CMAKE_COMMAND}" -D "COMPILER=${cxx}" -D "FLAGS=${flags}"
    -D "HEADER=${PROJECT_SOURCE_DIR}/include/introspective.h" -D "WORK=${work}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/macros.cmake")

get_target_property(gtest_include GTest::gtest_main INTERFACE_INCLUDE_DIRECTORIES)
find_path(catch2_include catch2/catch_test_macros.hpp)
find_path(doctest_include doctest/doctest.h)
set(framework 0)
foreach(name IN ITEMS short_names GoogleTest Catch2 doctest)
    set(include "")
    if(name STREQUAL GoogleTest AND gtest_include)
        set(include "${gtest_include}")
    elseif(name STREQUAL Catch2)
        set(include "${catch2_include}")
    elseif(name STREQUAL doctest)
        set(include "${doctest_include}")
    endif()
    if(include MATCHES "NOTFOUND")
        add_skipped_test(macros_with_${name} "${name} is not installed")
    else()
        set(options "")
        foreach(directory IN LISTS include)
            # The compiler must find its own folders in its own order.
            if(NOT directory MATCHES "^\\$" AND NOT directory IN_LIST CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
                list(APPEND options -isystem "${directory}")
            endif()
        endforeach()
        foreach(first IN ITEMS 0 1)
            set(suffix "")
            if(first)
                set(suffix "_last")
            endif()
            add_test(NAME macros_with_${name}${suffix} COMMAND "${cxx}" ${flags} ${options} -Wall -Wextra -Wpedantic
                -Werror -DFRAMEWORK=${framework} -DHEADER_FIRST=${first} -fsyntax-only
                "${CMAKE_CURRENT_SOURCE_DIR}/other_macros.cpp")
        endforeach()
    endif()
    math(EXPR framework "${framework} + 1")
endforeach()

# ----- installation

if(INTROSPECTIVE_INSTALL)
    add_test(NAME install COMMAND "${CMAKE_COMMAND}"
        -D "BUILD=${PROJECT_BINARY_DIR}" -D "SOURCE=${PROJECT_SOURCE_DIR}" -D "WORK=${work}/install" -D CONFIG=$<CONFIG>
        -D "CONSUMER=${CMAKE_CURRENT_SOURCE_DIR}/consumer" -D "COMPILER=${cxx}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/install.cmake")
endif()

# ----- examples

if(NOT INTROSPECTIVE_BUILD_EXAMPLES)
    return()
endif()

function(add_program_test name program)  # further arguments: definitions for run_and_compare.cmake
    set(definitions "")
    foreach(definition IN LISTS ARGN)
        list(APPEND definitions -D "${definition}")
    endforeach()
    add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}" -D "PROGRAM=$<TARGET_FILE:introspective_example_${program}>"
        ${definitions} -P "${CMAKE_CURRENT_SOURCE_DIR}/run_and_compare.cmake")
    set_tests_properties(${name} PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endfunction()

add_program_test(inspector_file inspector ARGUMENTS=inspector_input.txt EXPECTED=inspector_output.txt STATUS=1)
add_program_test(inspector_pipe inspector INPUT=inspector_input.txt EXPECTED=inspector_output.txt STATUS=1)
add_program_test(inspector_good_file inspector ARGUMENTS=inspector_good.txt TEXT=27.5 STATUS=0)
add_program_test(inspector_empty_file inspector ARGUMENTS=/dev/null STATUS=0)
add_program_test(inspector_no_file inspector ARGUMENTS=does_not_exist "TEXT=cannot read does_not_exist" STATUS=2)
add_program_test(inspector_directory inspector ARGUMENTS=several "TEXT=cannot read several" STATUS=2)
add_program_test(inspector_usage inspector "ARGUMENTS=a b" TEXT=usage: STATUS=2)
add_program_test(json_no_file json ARGUMENTS=does_not_exist "TEXT=cannot read does_not_exist" STATUS=2)
add_program_test(json_directory json ARGUMENTS=several "TEXT=cannot read several" STATUS=2)
add_program_test(json_mistake json ARGUMENTS=wrong.json "TEXT=wrong.json: line 3, column 3: Settings has no variable" STATUS=1)

if(EXISTS /dev/full)  # each attempt to write there fails, as on a full disk
    foreach(program IN ITEMS inspector json)
        add_test(NAME ${program}_full_disk
            COMMAND sh -c "\"$0\" < inspector_good.txt > /dev/full" $<TARGET_FILE:introspective_example_${program}>)
        set_tests_properties(${program}_full_disk PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            PASS_REGULAR_EXPRESSION "${program}: cannot write the output")
    endforeach()
endif()

set(has_python OFF)
if(NOT TARGET introspective_example_house)
    add_skipped_test(python "Python 3 is missing, package python3-dev")
elseif(has_sanitizer)
    add_skipped_test(python "Python cannot load a module that was built with -fsanitize")
else()
    set(has_python ON)
    add_test(NAME python COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/python_test.py"
        "$<TARGET_FILE_DIR:introspective_example_house>")
    set_tests_properties(python PROPERTIES ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()

add_test(NAME readme COMMAND "${CMAKE_COMMAND}"
    -D "SOURCE=${PROJECT_SOURCE_DIR}" -D "BUILD=${PROJECT_BINARY_DIR}" -D "WORK=${work}/readme" -D "COMPILER=${cxx}"
    -D "LUA=${LUA_FOUND}" -D "PYTHON=${has_python}"
    -D "PYTHON_PROGRAM=${Python3_EXECUTABLE}" -P "${CMAKE_CURRENT_SOURCE_DIR}/readme.cmake")
