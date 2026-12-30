# ctest groups (labels): calculation, opengl, pictures, window, collection.
find_package(GTest)
if(NOT GTest_FOUND)
  message(WARNING "The tests are left out: GoogleTest is missing (Debian and Ubuntu: apt install libgtest-dev)")
  return()
endif()

# The names and places of all programs, for the tests that start them.
set(lines "")
foreach(name IN LISTS GL_EXAMPLE_NAMES)
  string(APPEND lines "${name} $<TARGET_FILE:${name}>\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/programs.txt" CONTENT "${lines}")

function(gl_examples_test target)
  add_executable(${target} ${ARGN})
  target_link_libraries(${target} PRIVATE GTest::gtest)
  target_include_directories(${target} PRIVATE "${GL_EXAMPLES_ROOT}")
  target_compile_definitions(${target} PRIVATE
    PROGRAM_LIST="${CMAKE_CURRENT_BINARY_DIR}/programs.txt"
    SOURCE_FOLDER="${GL_EXAMPLES_ROOT}")
  gl_examples_warnings(${target})
endfunction()

function(gl_examples_skippable)
  set_tests_properties(${ARGN} PROPERTIES SKIP_REGULAR_EXPRESSION "\\[  SKIPPED \\]")
endfunction()

gl_examples_test(calculation_tests calculation_tests.cpp)
target_link_libraries(calculation_tests PRIVATE kit_core GTest::gtest_main)
foreach(part Noise Shapes HeightGrid Rings Tree Lightning Turntable Walker Camera Controls CommandLine Images Strokes)
  add_test(NAME calculation.${part} COMMAND calculation_tests --gtest_filter=${part}.*)
  set_tests_properties(calculation.${part} PROPERTIES LABELS calculation)
endforeach()

gl_examples_test(opengl_tests opengl_tests.cpp)
target_link_libraries(opengl_tests PRIVATE kit GTest::gtest_main)
foreach(part Program Noise Grass Snow Fire RingShader Material Tessellation Keyboard)
  add_test(NAME opengl.${part} COMMAND opengl_tests --gtest_filter=${part}.*)
  set_tests_properties(opengl.${part} PROPERTIES LABELS opengl)
  gl_examples_skippable(opengl.${part})
endforeach()

gl_examples_test(picture_tests picture_tests.cpp)
target_link_libraries(picture_tests PRIVATE kit_core)
foreach(name IN LISTS GL_EXAMPLE_NAMES)
  add_test(NAME pictures.${name} COMMAND picture_tests "--gtest_filter=*/${name}:${name}.*")
  set_tests_properties(pictures.${name} PROPERTIES LABELS pictures TIMEOUT 1200)
  gl_examples_skippable(pictures.${name})
endforeach()
add_test(NAME pictures.start COMMAND picture_tests "--gtest_filter=Start.*")
set_tests_properties(pictures.start PROPERTIES LABELS pictures)

find_package(X11)
find_program(XVFB_RUN xvfb-run)
if(X11_FOUND AND XVFB_RUN)
  gl_examples_test(window_tests window_tests.cpp)
  target_include_directories(window_tests PRIVATE "${X11_INCLUDE_DIR}")
  target_link_libraries(window_tests PRIVATE kit_core "${X11_LIBRARIES}")
  set(checked OFF)
  if("${CMAKE_CXX_FLAGS} ${CMAKE_EXE_LINKER_FLAGS}" MATCHES "-fsanitize=[^ ]*address")
    enable_language(C)
    add_library(keep_loaded MODULE keep_loaded.c)
    target_compile_options(keep_loaded PRIVATE -fno-sanitize=all)
    target_link_options(keep_loaded PRIVATE -fno-sanitize=all)
    add_dependencies(window_tests keep_loaded)
    set(checked ON)
  endif()
  foreach(part EveryExample Memory Behaviour)
    set(environment "")
    if(checked)
      set(options verify_asan_link_order=0)
      if(part STREQUAL "Memory")  # freed memory is held back for a while, by default up to 256 MB: that would look like growth
        string(APPEND options ":quarantine_size_mb=8")
      endif()
      set(environment "${CMAKE_COMMAND}" -E env "LD_PRELOAD=$<TARGET_FILE:keep_loaded>" "ASAN_OPTIONS=${options}")
    endif()
    add_test(NAME window.${part}
      COMMAND "${XVFB_RUN}" -a -s "-screen 0 1280x1024x24" ${environment} $<TARGET_FILE:window_tests> --gtest_filter=*${part}*)
    set_tests_properties(window.${part} PROPERTIES LABELS window TIMEOUT 1200)
    gl_examples_skippable(window.${part})
  endforeach()
else()
  message(STATUS "The tests with windows are left out: they need xvfb and libx11-dev")
endif()

add_test(NAME collection.readme
  COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/readme.sh" "${GL_EXAMPLES_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/programs.txt")
add_test(NAME collection.install
  COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/install.sh" "${CMAKE_BINARY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/programs.txt")
add_test(NAME collection.build
  COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/build_script.sh" "${GL_EXAMPLES_ROOT}")
set_tests_properties(collection.readme collection.install collection.build PROPERTIES
  LABELS collection TIMEOUT 1200 SKIP_RETURN_CODE 77)
