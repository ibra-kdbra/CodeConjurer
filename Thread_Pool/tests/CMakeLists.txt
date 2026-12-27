# CONFIG: the module of CMake before 3.20 gives the targets other names.
find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
  message(STATUS "GoogleTest was not found on this system and will be downloaded")
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

crew_program(crew_tests
  capacity_test.cpp
  construction_test.cpp
  loop_test.cpp
  scheduling_test.cpp
  second_unit.cpp
  shutdown_test.cpp
  stress_test.cpp
  submission_test.cpp
  support.hpp
  waiting_test.cpp
)
target_link_libraries(crew_tests PRIVATE GTest::gtest_main)
# The time limit only ends a test that hangs.
gtest_discover_tests(crew_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)

if(CREW_BUILD_EXAMPLES)
  add_test(NAME Example.FirstSteps COMMAND crew_first_steps)
  add_test(NAME Example.CountPrimes COMMAND crew_count_primes)
  add_test(NAME Example.BoundedQueue COMMAND crew_bounded_queue)
  set_tests_properties(Example.FirstSteps Example.CountPrimes Example.BoundedQueue PROPERTIES TIMEOUT 60)
endif()

# The benchmark itself is not a test, but it has to refuse what is no number instead of guessing one.
if(CREW_BUILD_BENCHMARK)
  foreach(argument 0 -3 5x many 99999999999999999999)
    add_test(NAME Benchmark.Refuses.${argument} COMMAND crew_benchmark ${argument})
    set_tests_properties(Benchmark.Refuses.${argument} PROPERTIES
      PASS_REGULAR_EXPRESSION "usage: crew_benchmark" TIMEOUT 60)
  endforeach()
endif()

# Installs the library and uses it from a project of its own, the way another program would.
add_test(NAME Package.CanBeInstalledAndFound
  COMMAND ${CMAKE_COMMAND} -DBUILD=${PROJECT_BINARY_DIR} -DSOURCE=${PROJECT_SOURCE_DIR} -DCONFIG=$<CONFIG>
          -DWORK=${CMAKE_CURRENT_BINARY_DIR}/package_test
          -DCONSUMER=${CMAKE_CURRENT_SOURCE_DIR}/package -DCOMPILER=${CMAKE_CXX_COMPILER} -DFLAGS=${CMAKE_CXX_FLAGS}
          -DGENERATOR=${CMAKE_GENERATOR} -P ${CMAKE_CURRENT_SOURCE_DIR}/package_test.cmake)
