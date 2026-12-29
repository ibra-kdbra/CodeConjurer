cmake_minimum_required(VERSION 3.16...4.0)
project(lanthorn VERSION 1.0.0 DESCRIPTION "Real-time 3D renderer for many lights and shadows" LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

add_library(lanthorn_options INTERFACE)
target_compile_options(lanthorn_options INTERFACE -Wall -Wextra
  # The same numbers with every compiler: no fused multiplications that round differently.
  -ffp-contract=off)

find_package(Threads REQUIRED)
find_package(PNG REQUIRED)

add_library(lanthorn_core STATIC
  src/core/animation.cpp
  src/core/blocks.cpp
  src/core/box_tree.cpp
  src/core/builtin.cpp
  src/core/figure.cpp
  src/core/font.cpp
  src/core/files.cpp
  src/core/frame.cpp
  src/core/json.cpp
  src/core/math.cpp
  src/core/mesh.cpp
  src/core/model_file.cpp
  src/core/patterns.cpp
  src/core/picture.cpp
  src/core/picture_files.cpp
  src/core/png_file.cpp
  src/core/pool.cpp
  src/core/scene.cpp
  src/core/scene_file.cpp
  src/core/shader_text.cpp
  src/core/shapes.cpp)
target_compile_features(lanthorn_core PUBLIC cxx_std_17)
target_include_directories(lanthorn_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(lanthorn_core PUBLIC Threads::Threads PRIVATE PNG::PNG lanthorn_options)

option(LANTHORN_RENDER "Draw with OpenGL" ON)
if(LANTHORN_RENDER)
  find_path(LANTHORN_GLCOREARB GL/glcorearb.h)
  if(LANTHORN_GLCOREARB)
    set(shader_dir ${CMAKE_CURRENT_SOURCE_DIR}/src/render/shaders)
    set(shader_source ${CMAKE_CURRENT_BINARY_DIR}/shaders.cpp)
    file(GLOB shader_files CONFIGURE_DEPENDS ${shader_dir}/*.glsl)
    add_custom_command(OUTPUT ${shader_source}
      COMMAND ${CMAKE_COMMAND} -DFROM=${shader_dir} -DTO=${shader_source} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
      DEPENDS ${shader_files} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
    add_library(lanthorn_render STATIC src/render/renderer.cpp ${shader_source})
    target_include_directories(lanthorn_render PRIVATE src/core src/render ${LANTHORN_GLCOREARB})
    target_link_libraries(lanthorn_render PUBLIC lanthorn_core PRIVATE lanthorn_options)
  else()
    message(STATUS "lanthorn: no GL/glcorearb.h (libgl-dev), drawing is left out")
  endif()
endif()
if(TARGET lanthorn_render)
  find_path(LANTHORN_EGL EGL/egl.h)
  find_library(LANTHORN_EGL_LIBRARY EGL)
  if(LANTHORN_EGL AND LANTHORN_EGL_LIBRARY)
    target_sources(lanthorn_render PRIVATE src/render/headless.cpp)
    target_include_directories(lanthorn_render PRIVATE ${LANTHORN_EGL})
    target_link_libraries(lanthorn_render PUBLIC $<BUILD_INTERFACE:${LANTHORN_EGL_LIBRARY}> $<INSTALL_INTERFACE:EGL>)
    set(LANTHORN_HAS_EGL ON)
  else()
    message(STATUS "lanthorn: no EGL (libegl-dev), pictures without a screen are left out")
  endif()
endif()

add_library(lanthorn_app STATIC src/app/options.cpp)
target_include_directories(lanthorn_app PUBLIC src/app)
target_link_libraries(lanthorn_app PUBLIC lanthorn_core PRIVATE lanthorn_options)

add_executable(lanthorn src/app/main.cpp src/app/files.cpp src/app/graphics.cpp src/app/view.cpp)
target_compile_definitions(lanthorn PRIVATE LANTHORN_VERSION="${PROJECT_VERSION}")
target_link_libraries(lanthorn PRIVATE lanthorn_app lanthorn_options)
if(TARGET lanthorn_render)
  target_link_libraries(lanthorn PRIVATE lanthorn_render)
  if(LANTHORN_HAS_EGL)
    target_compile_definitions(lanthorn PRIVATE LANTHORN_HAS_EGL)
  endif()
  find_package(SDL2 QUIET)
  if(SDL2_FOUND)
    target_compile_definitions(lanthorn PRIVATE LANTHORN_HAS_WINDOW)
    if(TARGET SDL2::SDL2)
      target_link_libraries(lanthorn PRIVATE SDL2::SDL2)
    else()
      target_include_directories(lanthorn PRIVATE ${SDL2_INCLUDE_DIRS})
      target_link_libraries(lanthorn PRIVATE ${SDL2_LIBRARIES})
    endif()
  else()
    message(STATUS "lanthorn: no SDL2 (libsdl2-dev), the window is left out")
  endif()
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
set(installed lanthorn lanthorn_core lanthorn_options)
if(TARGET lanthorn_render)
  list(APPEND installed lanthorn_render)
endif()
set_target_properties(lanthorn_core PROPERTIES EXPORT_NAME core)
if(TARGET lanthorn_render)
  set_target_properties(lanthorn_render PROPERTIES EXPORT_NAME render)
  add_library(lanthorn::render ALIAS lanthorn_render)
endif()
add_library(lanthorn::core ALIAS lanthorn_core)
target_include_directories(lanthorn_core SYSTEM INTERFACE $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
set_property(TARGET lanthorn_core PROPERTY INTERFACE_INCLUDE_DIRECTORIES $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
install(TARGETS ${installed} EXPORT lanthornTargets RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/lanthorn DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT lanthornTargets NAMESPACE lanthorn:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/lanthorn)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/lanthornConfig.cmake
  "include(CMakeFindDependencyMacro)\nfind_dependency(Threads)\nfind_dependency(PNG)\ninclude(\"\${CMAKE_CURRENT_LIST_DIR}/lanthornTargets.cmake\")\n")
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/lanthornConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lanthornConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/lanthornConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/lanthorn)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
