find_package(GTest QUIET)
if(NOT GTest_FOUND)
    message(STATUS "opword: GoogleTest was not found and is downloaded")
    include(FetchContent)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz)
    FetchContent_MakeAvailable(googletest)
    if(NOT TARGET GTest::gtest_main)
        add_library(GTest::gtest_main ALIAS gtest_main)
    endif()
endif()
find_package(Threads REQUIRED)
find_package(Python3 QUIET COMPONENTS Interpreter)

# Every header alone and twice, and all headers in both orders, each in a source file of its own.
file(GLOB_RECURSE headers RELATIVE ${PROJECT_SOURCE_DIR}/include CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/include/*.hpp)
set(header_sources "")
set(forward "")
set(backward "")
foreach(header IN LISTS headers)
    string(MAKE_C_IDENTIFIER ${header} name)
    set(source ${CMAKE_CURRENT_BINARY_DIR}/headers/${name}.cpp)
    file(GENERATE OUTPUT ${source} CONTENT "#include <${header}>\n#include <${header}>\n")
    list(APPEND header_sources ${source})
    string(APPEND forward "#include <${header}>\n")
    string(PREPEND backward "#include <${header}>\n")
endforeach()
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/headers/forward.cpp
    CONTENT "${forward}bool in_first_file(int x) { return x <opword::is> 1 or 2; }\n")
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/headers/backward.cpp
    CONTENT "${backward}bool in_second_file(int x) { return x <opword::is> 1 or 2; }\n")
list(APPEND header_sources ${CMAKE_CURRENT_BINARY_DIR}/headers/forward.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/headers/backward.cpp)
set_source_files_properties(${header_sources} PROPERTIES GENERATED ON)

add_executable(opword-tests
    arithmetic_test.cpp
    choice_test.cpp
    comparison_test.cpp
    global_names_test.cpp
    headers_test.cpp
    membership_test.cpp
    own_words_test.cpp
    tolerance_test.cpp
    uncommon_types_test.cpp
    visible_words_test.cpp
    ${header_sources})
add_executable(opword-referee referee.cpp)
foreach(target opword-tests opword-referee)
    target_link_libraries(${target} PRIVATE opword::opword Threads::Threads)
    target_compile_options(${target} PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -pedantic-errors>)
endforeach()
target_link_libraries(opword-tests PRIVATE GTest::gtest_main)

add_test(NAME unit COMMAND opword-tests)

if(NOT Python3_FOUND)
    message(STATUS "opword: Python 3 was not found, the tests that need a script are left out")
    return()
endif()

set(python ${Python3_EXECUTABLE} -B)
set(scripts ${CMAKE_CURRENT_SOURCE_DIR})
set(include ${PROJECT_SOURCE_DIR}/include)
set(standard ${CMAKE_CXX_STANDARD})
if(NOT standard)
    set(standard 17)
endif()
separate_arguments(flags UNIX_COMMAND "${CMAKE_CXX_FLAGS}")

add_test(NAME referee COMMAND ${python} ${scripts}/referee.py $<TARGET_FILE:opword-referee>)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_test(NAME refused COMMAND ${python} ${scripts}/refused.py ${include} ${CMAKE_CXX_COMPILER} -std=c++${standard})
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME machine_code COMMAND ${python} ${scripts}/codegen.py ${include} ${CMAKE_CXX_COMPILER})
    endif()
    if(OPWORD_BUILD_DEMO)
        add_test(NAME readme COMMAND ${python} ${scripts}/readme.py ${PROJECT_SOURCE_DIR}/README.md ${include}
            $<TARGET_FILE:opword-demo> ${CMAKE_CXX_COMPILER} ${flags})
        add_test(NAME demo COMMAND ${python} ${scripts}/demo.py $<TARGET_FILE:opword-demo> ${include})
    endif()
    add_test(NAME install_with_cmake COMMAND ${python} ${scripts}/install.py cmake ${PROJECT_SOURCE_DIR}
        ${CMAKE_CXX_COMPILER} ${CMAKE_COMMAND})
    find_program(MESON_EXECUTABLE meson)
    if(MESON_EXECUTABLE)
        add_test(NAME install_with_meson COMMAND ${python} ${scripts}/install.py meson ${PROJECT_SOURCE_DIR}
            ${CMAKE_CXX_COMPILER} ${MESON_EXECUTABLE})
    else()
        message(STATUS "opword: Meson was not found, the installation with Meson is not tested")
    endif()
endif()
