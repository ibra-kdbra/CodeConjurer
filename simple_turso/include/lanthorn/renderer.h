// Draws scenes with OpenGL 3.3 core into any current context.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "lanthorn/frame.h"
#include "lanthorn/shader_text.h"

namespace lanthorn {

struct RenderOptions {
  Shadows shadows = Shadows::normal;
  bool ambient_occlusion = false;
  bool occlusion_culling = true;
  bool show_boxes = false;       // boxes of the models and volumes of the lights
  bool show_shadow_maps = false;
  std::vector<std::string> text;  // lines in the top left corner
};

struct FrameStats {
  std::size_t objects = 0;    // models in the scene
  std::size_t seen = 0;       // in the view volume
  std::size_t drawn = 0;
  std::size_t occluded = 0;   // left out because they are hidden
  std::size_t draw_calls = 0;
  std::size_t triangles = 0;
  std::size_t lights = 0;
  std::size_t maps_drawn = 0;
  std::size_t maps_kept = 0;
  std::size_t dropped_lights = 0;
  std::size_t dropped_shadows = 0;
  double collect_ms = 0;  // planning the frame
  double sort_ms = 0;     // grouping and filling buffers
  double shadow_ms = 0;
  double picture_ms = 0;
  double gpu_ms = -1;     // of the graphics card for an earlier frame; below 0 without timers
};

class Renderer {
 public:
  using GetProc = void* (*)(const char* name);
  // A context must be current now and at every later call. With `check_errors`, errors of OpenGL throw Error after each pass.
  // Throws Error if OpenGL is older than 3.3.
  explicit Renderer(GetProc get, bool check_errors = false, Report report = {});
  ~Renderer();
  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  // Draws the picture of the camera into a framebuffer of the context; 0 is the window.
  FrameStats draw(const Scene& scene, ObjectId camera, int width, int height, const RenderOptions& options, unsigned framebuffer = 0, Pool* pool = nullptr);
  // The same into a picture with red, green, blue and alpha.
  Picture capture(const Scene& scene, ObjectId camera, int width, int height, const RenderOptions& options, FrameStats* stats = nullptr, Pool* pool = nullptr);
  // Forgets shadow maps and what was seen, for another scene.
  void reset();
  void finish();                    // waits for the graphics card
  std::string description() const;  // name and version of the driver
  // Compiles a program of the given shader files. Throws Error with file, line and the text of the compiler.
  unsigned build_program(const std::string& name, const std::vector<std::string>& defines, const ShaderSource& source);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

// An OpenGL context without any screen, made with EGL. Throws Error with the reason if the system cannot give one.
class Headless {
 public:
  Headless();
  ~Headless();
  Headless(const Headless&) = delete;
  Headless& operator=(const Headless&) = delete;
  static void* get_proc(const char* name);

 private:
  void* display_ = nullptr;
  void* context_ = nullptr;
};

}  // namespace lanthorn
