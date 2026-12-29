# The tests need nothing but a compiler. Those that open a window are skipped where no virtual display is available.

add_executable(chess3d_tests
  main.cpp
  files_test.cpp
  notation_test.cpp
  picture_test.cpp
  rules_test.cpp
  scene_test.cpp
  search_test.cpp
  session_test.cpp
  thinker_test.cpp)
target_link_libraries(chess3d_tests PRIVATE chess3d chess3d_options)

foreach(group rules endings fen san pgn search thinker numbers files storage camera picking shapes lettering layout session picture)
  add_test(NAME ${group} COMMAND chess3d_tests ${group})
  set_tests_properties(${group} PROPERTIES TIMEOUT 300)
endforeach()

# The library alone, as another program would use it: neither window nor OpenGL.
add_executable(library_use library_use.cpp)
target_link_libraries(library_use PRIVATE chess3d)
add_test(NAME library_use COMMAND library_use)

# Plays levels against each other; started by hand.
add_executable(level_match level_match.cpp)
target_link_libraries(level_match PRIVATE chess3d chess3d_options)

find_program(CHESS3D_SHELL sh)
if(UNIX AND CHESS3D_SHELL)
  add_test(NAME command_line COMMAND ${CHESS3D_SHELL} ${CMAKE_CURRENT_SOURCE_DIR}/command_line_test.sh $<TARGET_FILE:chess-3d>)
  set_tests_properties(command_line PROPERTIES TIMEOUT 300)
endif()

if(CHESS3D_HAS_WINDOW)
  add_executable(window_test window_test.cpp)
  target_link_libraries(window_test PRIVATE chess3d_window chess3d_options ${CMAKE_DL_LIBS})
  find_program(CHESS3D_XVFB xvfb-run)
  if(CHESS3D_XVFB)
    # Drawing is done by the processor, so the result does not depend on a graphics card. Without -noreset the display would
    # start again whenever the last window is closed.
    foreach(part screenshots game shapes_of_window)
      add_test(NAME window_${part} COMMAND ${CHESS3D_XVFB} -a -s "-screen 0 1366x768x24 -noreset" $<TARGET_FILE:window_test> ${part})
      set_tests_properties(window_${part} PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77
        ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/driver.supp")
    endforeach()
  else()
    message(STATUS "chess-3d: the window tests are left out, because xvfb-run is missing (Debian and Ubuntu: xvfb).")
  endif()
endif()
