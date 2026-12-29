find_package(GTest QUIET)
if(NOT GTest_FOUND)
  message(STATUS "GoogleTest is not installed (libgtest-dev), version 1.14.0 is downloaded")
  include(FetchContent)
  FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_executable(core_test
  config_test.cpp
  json_test.cpp
  protocol_test.cpp
  state_test.cpp
  store_test.cpp
  text_test.cpp)
target_link_libraries(core_test PRIVATE vitefa_core vitefa_warnings GTest::gtest_main)
target_compile_definitions(core_test PRIVATE VITEFA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
gtest_discover_tests(core_test)

add_executable(reader_test reader_test.cpp)
target_link_libraries(reader_test PRIVATE vitefa_system vitefa_reader vitefa_warnings Threads::Threads GTest::gtest_main)
gtest_discover_tests(reader_test)

if(TARGET vitefa_service)
  add_executable(service_test service_test.cpp)
  target_link_libraries(service_test PRIVATE vitefa_service vitefa_warnings GTest::gtest_main)
  gtest_discover_tests(service_test PROPERTIES TIMEOUT 120)

  add_executable(process_test process_test.cpp)
  target_link_libraries(process_test PRIVATE vitefa_service vitefa_reader vitefa_warnings Threads::Threads GTest::gtest_main)
  target_compile_definitions(process_test PRIVATE VITEFA_PROGRAM="$<TARGET_FILE:vitefa>")
  add_dependencies(process_test vitefa)
  gtest_discover_tests(process_test PROPERTIES TIMEOUT 120)

  # The commands of README.md with their output, and the examples in it.
  add_executable(example_shop ${PROJECT_SOURCE_DIR}/examples/shop.cpp)
  target_link_libraries(example_shop PRIVATE vitefa::reader vitefa_warnings)
  add_executable(documentation_test documentation_test.cpp)
  target_link_libraries(documentation_test PRIVATE vitefa_core vitefa_warnings Threads::Threads GTest::gtest_main)
  target_compile_definitions(documentation_test PRIVATE
    VITEFA_PROGRAM="$<TARGET_FILE:vitefa>"
    VITEFA_EXAMPLE="$<TARGET_FILE:example_shop>"
    VITEFA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
  add_dependencies(documentation_test vitefa example_shop)
  gtest_discover_tests(documentation_test PROPERTIES TIMEOUT 120)

  # Installs into a new directory and builds a program against the result.
  add_test(NAME installation COMMAND ${CMAKE_COMMAND}
    -D BUILD_DIR=${PROJECT_BINARY_DIR}
    -D SOURCE_DIR=${PROJECT_SOURCE_DIR}
    -D WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/installation
    -D CXX=${CMAKE_CXX_COMPILER}
    -D CONFIG=$<CONFIG>
    -D FLAGS=${CMAKE_CXX_FLAGS}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/installation_test.cmake)
  set_tests_properties(installation PROPERTIES TIMEOUT 120)

  # Not a test: measures the times in README.md.
  add_executable(vitefa_benchmark benchmark.cpp)
  target_link_libraries(vitefa_benchmark PRIVATE vitefa_service vitefa_reader vitefa_warnings GTest::gtest)
endif()
