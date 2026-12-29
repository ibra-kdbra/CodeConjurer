# The common part: window, command line, camera, small OpenGL helpers.
# Everything that needs no OpenGL and no display.
add_library(kit_core STATIC
  camera.cpp commandline.cpp controls.cpp heightgrid.cpp image.cpp noise.cpp shapes.cpp strokes.cpp)
target_include_directories(kit_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(kit_core PUBLIC $<IF:$<TARGET_EXISTS:glm::glm>,glm::glm,glm> PRIVATE PNG::PNG)
gl_examples_warnings(kit_core)

add_library(kit STATIC gpu.cpp offscreen.cpp overlay.cpp program.cpp run.cpp window.cpp)
target_link_libraries(kit PUBLIC kit_core OpenGL::OpenGL PRIVATE OpenGL::EGL glfw)
gl_examples_warnings(kit)
embed_shaders(kit sharedShaders "${CMAKE_CURRENT_SOURCE_DIR}/glsl")
