# patternkit: the reusable building blocks. Header-only, no dependency but the threads of the system.
find_package(Threads REQUIRED)

add_library(patternkit INTERFACE)
add_library(patternkit::patternkit ALIAS patternkit)
target_include_directories(patternkit INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_compile_features(patternkit INTERFACE cxx_std_17)
target_link_libraries(patternkit INTERFACE Threads::Threads)

if(BUILD_TESTING)
  # The programs of the README, one for each block. The test of the README runs them.
  foreach(block signal history factory_registry shared_store state_machine cloneable lazy)
    add_executable(example_${block} examples/${block}.cpp)
    target_link_libraries(example_${block} PRIVATE patternkit)
    patterns_warnings(example_${block})
  endforeach()

  add_executable(blocks_benchmark benchmark/blocks_benchmark.cpp)
  target_link_libraries(blocks_benchmark PRIVATE patternkit)
  patterns_warnings(blocks_benchmark)
  # Only that it runs; the times depend on the machine.
  add_test(NAME kit.benchmark_runs COMMAND blocks_benchmark 1000)
  set_tests_properties(kit.benchmark_runs PROPERTIES TIMEOUT 60)

  patterns_unit_tests(kit_tests LIBRARIES patternkit SOURCES
    tests/cloneable_test.cpp
    tests/factory_registry_test.cpp
    tests/history_test.cpp
    tests/lazy_test.cpp
    tests/shared_store_test.cpp
    tests/signal_test.cpp
    tests/state_machine_test.cpp
  )
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
set(PATTERNKIT_CONFIG_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/patternkit)
configure_package_config_file(patternkit-config.cmake.in patternkit-config.cmake
  INSTALL_DESTINATION ${PATTERNKIT_CONFIG_DIR})
write_basic_package_version_file(patternkit-config-version.cmake
  VERSION ${design_patterns_VERSION} COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)

install(DIRECTORY include/patternkit DESTINATION include)
install(TARGETS patternkit EXPORT patternkit-targets)
install(EXPORT patternkit-targets NAMESPACE patternkit:: DESTINATION ${PATTERNKIT_CONFIG_DIR})
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/patternkit-config.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/patternkit-config-version.cmake
  DESTINATION ${PATTERNKIT_CONFIG_DIR})
