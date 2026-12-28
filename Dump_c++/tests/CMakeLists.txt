find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

# The library: files in memory, written by the tests themselves.
add_executable(unit_tests
  support/class_file.cpp
  support/elf_builder.cpp
  support/json_reader.cpp
  support/reports.cpp
  ../src/app/command_line.cpp
  unit/archive_test.cpp
  unit/byte_view_test.cpp
  unit/class_catalog_test.cpp
  unit/command_line_test.cpp
  unit/comparison_test.cpp
  unit/damaged_files_test.cpp
  unit/elf_file_test.cpp
  unit/json_writer_test.cpp
  unit/machine_test.cpp
  unit/name_pattern_test.cpp
  unit/other_machines_test.cpp
  unit/readable_names_test.cpp
  unit/symbol_index_test.cpp
  unit/symbol_report_test.cpp
  unit/text_test.cpp
  unit/virtual_tables_test.cpp)
target_include_directories(unit_tests PRIVATE support ../src/app)
target_link_libraries(unit_tests PRIVATE abidump_core abidump_options GTest::gtest GTest::gtest_main)
gtest_discover_tests(unit_tests PROPERTIES LABELS unit TIMEOUT 300 DISCOVERY_TIMEOUT 60)

# The finished program: run with files that the compilers of this machine have made.
if(UNIX)
  add_executable(build_samples tools/build_samples.cpp)
  target_link_libraries(build_samples PRIVATE abidump_options)
  set_target_properties(build_samples PROPERTIES CXX_CLANG_TIDY "")

  find_program(ABIDUMP_GCC NAMES g++ DOC "GCC for the samples of the tests")
  find_program(ABIDUMP_CLANG NAMES clang++ clang++-18 DOC "Clang for the samples of the tests")
  find_program(ABIDUMP_LLD NAMES ld.lld ld.lld-18 DOC "Linker for the samples of other machines")
  find_program(ABIDUMP_STRIP NAMES strip)
  find_program(ABIDUMP_OBJCOPY NAMES objcopy)
  find_program(ABIDUMP_AR NAMES ar)
  set(tools "")
  foreach(tool GCC CLANG STRIP OBJCOPY AR LLD)
    if(ABIDUMP_${tool})
      list(APPEND tools "${ABIDUMP_${tool}}")
    else()
      list(APPEND tools "-")
    endif()
  endforeach()

  file(GLOB sample_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/samples/*")
  set(samples "${CMAKE_CURRENT_BINARY_DIR}/samples")
  add_custom_command(
    OUTPUT "${samples}/manifest.txt"
    COMMAND build_samples "${CMAKE_CURRENT_SOURCE_DIR}/samples" "${samples}" ${tools}
    DEPENDS build_samples ${sample_sources}
    COMMENT "Building the samples for the tests"
    VERBATIM)

  add_executable(system_tests
    "${samples}/manifest.txt"
    support/class_file.cpp
    support/elf_builder.cpp
    support/json_reader.cpp
    support/process.cpp
    support/samples.cpp
    support/tables.cpp
    system/damaged_samples_test.cpp
    system/kinds_of_files_test.cpp
    system/performance_test.cpp
    system/program_test.cpp
    system/referee_test.cpp
    system/requirements_test.cpp)
  target_include_directories(system_tests PRIVATE support)
  target_compile_definitions(system_tests PRIVATE
    ABIDUMP_PROGRAM="$<TARGET_FILE:abidump>"
    ABIDUMP_SAMPLES="${samples}")
  target_link_libraries(system_tests PRIVATE abidump_options GTest::gtest GTest::gtest_main)
  add_dependencies(system_tests abidump)
  gtest_discover_tests(system_tests PROPERTIES LABELS system TIMEOUT 300 DISCOVERY_TIMEOUT 60)
endif()
