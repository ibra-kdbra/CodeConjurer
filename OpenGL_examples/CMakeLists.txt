cmake_minimum_required(VERSION 3.16...3.28)
project(opengl_examples LANGUAGES CXX)

include(cmake/GlExample.cmake)
include(CTest)

option(PROGRAMS_BESIDE_SOURCES "Put each program into NAME/build/ of the source folder" OFF)

set(GL_EXAMPLE_NAMES
  triangle rotating_cube mouse_control texture_plane sphere_light terrain_camera
  bumpmapping framebuffer lod_terrain shadow_mapping ambient_occlusion grass
  water sky particles tree atmospheric_scattering volumetric_clouds
  texture_filtering tessellation_shader volumetric_light deferred_shading
  pbr_lighting magic_effects)
set(GL_EXAMPLES_ONLY "" CACHE STRING "Names of the examples to build; empty: all")
if(GL_EXAMPLES_ONLY)
  set(GL_EXAMPLE_NAMES ${GL_EXAMPLES_ONLY})
endif()

foreach(name IN LISTS GL_EXAMPLE_NAMES)
  add_subdirectory(${name})
  if(PROGRAMS_BESIDE_SOURCES)
    set_target_properties(${name} PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${name}/build")
  endif()
endforeach()

install(FILES README.md DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(DIRECTORY doc/ DESTINATION "${CMAKE_INSTALL_DOCDIR}/doc")

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
