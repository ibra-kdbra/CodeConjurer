find_package(GTest QUIET)
if(NOT GTest_FOUND)
    message(STATUS "GenXPassword: GoogleTest not installed, downloading v1.14.0")
    include(FetchContent)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
        URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
    FetchContent_MakeAvailable(googletest)
endif()
if(NOT TARGET GTest::gtest_main)
    # CMake before 3.20 has other names for them.
    add_library(GTest::gtest INTERFACE IMPORTED)
    set_target_properties(GTest::gtest PROPERTIES INTERFACE_LINK_LIBRARIES GTest::GTest)
    add_library(GTest::gtest_main INTERFACE IMPORTED)
    set_target_properties(GTest::gtest_main PROPERTIES INTERFACE_LINK_LIBRARIES "GTest::Main;GTest::GTest")
endif()
include(GoogleTest)

add_executable(genx_core_tests
    biguint_test.cpp
    cli_test.cpp
    passphrase_test.cpp
    password_test.cpp
    random_test.cpp
    unicode_test.cpp
    test_sources.h)
target_link_libraries(genx_core_tests PRIVATE genx_cli genx_warnings GTest::gtest_main)
gtest_discover_tests(genx_core_tests DISCOVERY_TIMEOUT 60)

if(TARGET genxpass)
    set(GENX_PRELOAD "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING AND NOT CMAKE_CXX_FLAGS MATCHES "-static")
        add_library(genx_broken_getrandom MODULE broken_getrandom.cpp)
        target_link_libraries(genx_broken_getrandom PRIVATE genx_warnings)
        set(GENX_PRELOAD -DPRELOAD=$<TARGET_FILE:genx_broken_getrandom>)
    endif()
    # The emulator, if there is one, such as wine for a Windows build on Linux, comes in front of the program.
    add_test(NAME CliProcess COMMAND ${CMAKE_COMMAND}
        "-DGENXPASS=${CMAKE_CROSSCOMPILING_EMULATOR};$<TARGET_FILE:genxpass>" ${GENX_PRELOAD}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_process_test.cmake)
endif()

if(TARGET GenXPassword AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_program(GENX_BASH bash)
    if(GENX_BASH)
        foreach(script install install_debian)
            add_test(NAME Script_${script} COMMAND ${CMAKE_COMMAND}
                -DSCRIPT=${GenXPassword_SOURCE_DIR}/install_scripts/${script}.sh
                -DBUILD_DIR=${GenXPassword_BINARY_DIR} -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/${script}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/install_script_test.cmake)
        endforeach()
    endif()
endif()

if(TARGET genx_gui)
    find_package(${GENX_QT} QUIET COMPONENTS Test)
    if(TARGET ${GENX_QT}::Test)
        add_executable(genx_gui_tests gui_test.cpp ${GENX_RESOURCES})
        set_target_properties(genx_gui_tests PROPERTIES AUTORCC ON)
        target_compile_definitions(genx_gui_tests PRIVATE GENX_SOURCE_DIR="${GenXPassword_SOURCE_DIR}")
        target_link_libraries(genx_gui_tests PRIVATE genx_gui genx_warnings ${GENX_QT}::Test GTest::gtest)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CXX_FLAGS MATCHES "-static")
            target_sources(genx_gui_tests PRIVATE broken_getrandom.cpp)
            target_compile_definitions(genx_gui_tests PRIVATE GENX_BROKEN_GETRANDOM)
        endif()
        # One process: starting Qt again for every test would only cost time.
        add_test(NAME Gui COMMAND genx_gui_tests)
        set_tests_properties(Gui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    else()
        message(STATUS "GenXPassword: ${GENX_QT} Test not found, skipping the tests of the graphical program")
    endif()
endif()
