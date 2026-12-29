add_executable(trace trace.cpp)
target_link_libraries(trace PRIVATE injecthook hook_settings)

add_library(fixed_clock MODULE clock/fixed_clock.cpp)
target_link_libraries(fixed_clock PRIVATE injecthook hook_settings)
set_target_properties(fixed_clock PROPERTIES PREFIX "")

add_executable(clock clock/clock.cpp)
target_link_libraries(clock PRIVATE hook_settings ${CMAKE_DL_LIBS})
