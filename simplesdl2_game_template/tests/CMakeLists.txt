find_package(Threads REQUIRED)

# Every TEST(name) of a file becomes a test of its own: tests/sim_test.cpp gives sim.ways_of_the_table and so on.
function(add_tests part)
  add_executable(${part}_test ${part}_test.cpp)
  target_link_libraries(${part}_test PRIVATE ${ARGN} warnings)
  file(STRINGS ${part}_test.cpp lines REGEX "^TEST\\([a-z_0-9]+\\)")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${part}_test.cpp)
  foreach(line IN LISTS lines)
    string(REGEX REPLACE "^TEST\\(([a-z_0-9]+)\\).*" "\\1" name "${line}")
    add_test(NAME ${part}.${name} COMMAND ${part}_test ${name})
  endforeach()
endfunction()

add_tests(sim muster Threads::Threads)
add_tests(map muster)
add_tests(control control)
add_tests(options app)
# No other test runs at the same time as the one that measures.
set_tests_properties(sim.speed_of_large_worlds sim.speed_with_many_sizes PROPERTIES RUN_SERIAL ON)

file(GLOB scripts CONFIGURE_DEPENDS scripts/*.txt)
foreach(script IN LISTS scripts)
  get_filename_component(name ${script} NAME_WE)
  file(STRINGS ${script} first LIMIT_COUNT 1)
  set(options)
  if(first MATCHES "^# options: (.*)$")
    separate_arguments(options UNIX_COMMAND "${CMAKE_MATCH_1}")
  endif()
  add_test(NAME script.${name} COMMAND game --headless --script ${script} ${options})
endforeach()

if(HAVE_WINDOW)
  add_tests(view view)
  add_test(NAME program COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/program.sh $<TARGET_FILE:game> $<TARGET_FILE:scout> ${MAPS_DIR})
else()
  add_test(NAME program COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/program.sh $<TARGET_FILE:game> - ${MAPS_DIR})
endif()
add_test(NAME install COMMAND ${CMAKE_COMMAND}
  -DBUILD=${CMAKE_BINARY_DIR} -DCONFIG=$<CONFIG> -DCXX=${CMAKE_CXX_COMPILER} "-DFLAGS=${CMAKE_CXX_FLAGS}"
  -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/use_library -DWORK=${CMAKE_CURRENT_BINARY_DIR}/install_test
  -P ${CMAKE_CURRENT_SOURCE_DIR}/install.cmake)
