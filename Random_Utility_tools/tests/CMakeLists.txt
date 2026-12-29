find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(STATUS "GoogleTest is not installed; it is downloaded")
  include(FetchContent)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()

foreach(name formats opn_table tools)
  add_executable(${name}_test ${name}_test.cpp)
  target_link_libraries(${name}_test PRIVATE fmtools GTest::gtest_main)
  add_test(NAME ${name} COMMAND ${name}_test)
endforeach()
target_compile_definitions(tools_test PRIVATE FM_VERSION="${PROJECT_VERSION}")

add_executable(damaged_files damaged_files.cpp)
target_link_libraries(damaged_files PRIVATE fmpatches)
add_test(NAME damaged_files COMMAND damaged_files)

# The programs from outside, the commands in the README, and the C header with real compilers
find_package(Python3 3.9 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
  add_test(NAME programs COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/run_programs.py
    $<TARGET_FILE_DIR:bnk2mml> ${PROJECT_SOURCE_DIR} ${CMAKE_CXX_COMPILER})
else()
  message(STATUS "Python 3.9 is missing: the programs are not tested from outside")
endif()

set_tests_properties(formats opn_table tools damaged_files PROPERTIES TIMEOUT 300)
