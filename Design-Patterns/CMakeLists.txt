cmake_minimum_required(VERSION 3.16)
project(design_patterns VERSION 1.0.0 LANGUAGES CXX)

include(cmake/PatternCategory.cmake)

add_subdirectory(common)
add_subdirectory(kit)
add_subdirectory(behavioral)
add_subdirectory(creational)
add_subdirectory(structural)
add_pattern_program(behavioral creational structural)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(TARGETS patterns RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(BUILD_SHARED_LIBS)
  install(TARGETS patterns_common patterns_behavioral patterns_creational patterns_structural
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
  if(APPLE)
    set(origin @loader_path)
  else()
    set(origin $ORIGIN)
  endif()
  set_target_properties(patterns PROPERTIES INSTALL_RPATH "${origin}/../${CMAKE_INSTALL_LIBDIR}")
  set_target_properties(patterns_common patterns_behavioral patterns_creational patterns_structural
    PROPERTIES INSTALL_RPATH "${origin}")
endif()
