find_package(${QT} REQUIRED COMPONENTS Test)

add_library(wordproc-support STATIC support.cpp)
target_include_directories(wordproc-support PUBLIC .)
target_link_libraries(wordproc-support PUBLIC wordproc-core ${QT}::Widgets ${QT}::Test)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # Qt's own macro QSKIP is meant: QSKIP("reason") has no second argument.
    target_compile_options(wordproc-support PUBLIC -Wno-gnu-zero-variadic-macro-arguments)
endif()

foreach(name text formats markdown files window program)
    add_executable(test_${name} test_${name}.cpp)
    target_link_libraries(test_${name} PRIVATE wordproc-support)
    add_test(NAME ${name} COMMAND test_${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 300)
endforeach()
target_compile_definitions(test_text PRIVATE WORDPROC_SOURCES="${PROJECT_SOURCE_DIR}/src")
target_link_libraries(test_window PRIVATE wordproc-gui)
add_dependencies(test_program WordProc)
target_compile_definitions(test_program PRIVATE
    WORDPROC_PROGRAM="$<TARGET_FILE:WordProc>"
    WORDPROC_BUILD="${PROJECT_BINARY_DIR}"
    WORDPROC_CMAKE="${CMAKE_COMMAND}"
    WORDPROC_CONFIG="$<CONFIG>")
