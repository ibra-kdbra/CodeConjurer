add_executable(trig_tests
  main.cpp
  calculation_test.cpp
  drawing_test.cpp
  boundary_test.cpp
  program_test.cpp)
target_link_libraries(trig_tests PRIVATE trig_app trig_options)
if(TRIG_PNG AND PNG_FOUND)
  target_link_libraries(trig_tests PRIVATE PNG::PNG)
  target_compile_definitions(trig_tests PRIVATE TRIG_TEST_PNG)
endif()
foreach(group numbers functions marks table view curves raster letters layout animation reading files options session render)
  add_test(NAME ${group} COMMAND trig_tests ${group})
  set_tests_properties(${group} PROPERTIES TIMEOUT 300)
endforeach()

find_program(TRIG_SHELL sh)
if(UNIX AND TRIG_SHELL)
  add_test(NAME command_line COMMAND ${TRIG_SHELL} ${CMAKE_CURRENT_SOURCE_DIR}/command_line_test.sh $<TARGET_FILE:TrigonometricFunctions>)
  set_tests_properties(command_line PROPERTIES TIMEOUT 300)
endif()

if(TRIG_HAS_WINDOW)
  add_executable(window_test window_test.cpp)
  target_link_libraries(window_test PRIVATE trig_window trig_options ${CMAKE_DL_LIBS})
  find_program(TRIG_XVFB xvfb-run)
  if(TRIG_XVFB)
    # Drawing is done by the processor, so the result does not depend on a graphics card. Without -noreset the display would start again
    # whenever the last window is closed.
    foreach(screen 640x480 1366x768 3840x2160)
      add_test(NAME window_on_${screen} COMMAND ${TRIG_XVFB} -a -s "-screen 0 ${screen}x24 -noreset" $<TARGET_FILE:window_test> window)
      set_tests_properties(window_on_${screen} PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77
        ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/driver.supp")
    endforeach()
  else()
    message(STATUS "TrigonometricFunctions: the window tests are left out, because xvfb-run is missing (Debian and Ubuntu: xvfb).")
  endif()
endif()
