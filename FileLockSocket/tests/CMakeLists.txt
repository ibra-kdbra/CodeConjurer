find_package(Threads REQUIRED)
find_package(GTest CONFIG QUIET) # its own configuration, because CMake before 3.20 names the targets differently
if(NOT GTest_FOUND)
    message(STATUS "GoogleTest is not installed (package libgtest-dev); it is downloaded")
    include(FetchContent)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
        URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_library(filelock_test_support STATIC support.cpp)
target_include_directories(filelock_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/lib/src)
target_link_libraries(filelock_test_support
    PUBLIC filelock_core GTest::gtest Threads::Threads
    PRIVATE filelock_warnings)

add_executable(unit_tests
    container_test.cpp
    crypto_test.cpp
    files_test.cpp
    header_test.cpp
    legacy_test.cpp
    names_test.cpp
    options_test.cpp
    sockets_test.cpp
    transfer_test.cpp)
target_link_libraries(unit_tests PRIVATE filelock_app filelock_test_support GTest::gtest_main filelock_warnings)
gtest_discover_tests(unit_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

add_executable(resource_tests resource_test.cpp)
target_link_libraries(resource_tests PRIVATE filelock_test_support filelock_warnings)
gtest_discover_tests(resource_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

# System calls that fail on request; `--wrap` is known to all common linkers for Linux.
add_executable(failure_tests failing_calls_test.cpp)
target_link_libraries(failure_tests PRIVATE filelock_test_support GTest::gtest_main filelock_warnings)
foreach(call fsync fdatasync close renameat2 read write RAND_bytes)
    target_link_options(failure_tests PRIVATE "LINKER:--wrap=${call}")
endforeach()
gtest_discover_tests(failure_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

# The finished program, started as a separate process.
add_executable(program_tests program.cpp program_test.cpp terminal_test.cpp)
target_compile_definitions(program_tests PRIVATE FILELOCK_PROGRAM="$<TARGET_FILE:filelock>")
target_link_libraries(program_tests PRIVATE filelock_test_support GTest::gtest_main filelock_warnings)
add_dependencies(program_tests filelock)
gtest_discover_tests(program_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)
