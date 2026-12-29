// The window.
#include "common.h"

#ifndef LANTHORN_HAS_WINDOW

namespace lanthorn::app {
int run_view(const Options& options) {
  // A wrong scene file is reported as such, with or without a window.
  open_scene(options.files.empty() ? "rooms" : options.files[0], options, true);
  throw DisplayError("this program was built without SDL2 (libsdl2-dev), so it has no window");
}
}  // namespace lanthorn::app

#else

#include <SDL.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <set>

#include "controls.h"
#include "lanthorn/builtin.h"
#include "lanthorn/files.h"
#include "lanthorn/renderer.h"

namespace lanthorn::app {
namespace {

struct Window {
  SDL_Window* window = nullptr;
  SDL_GLContext context = nullptr;
  Window(int width, int height, bool fullscreen) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) throw DisplayError(std::string("no usable display: ") + SDL_GetError());
    // Without a display SDL can fall back to a driver that shows nothing; then nobody could ever end the program.
    const std::string driver = SDL_GetCurrentVideoDriver() != nullptr ? SDL_GetCurrentVideoDriver() : "";
    if ((driver == "offscreen" || driver == "dummy") && std::getenv("SDL_VIDEODRIVER") == nullptr) {
      close();
      throw DisplayError("there is no display to open a window on; 'lanthorn render' draws without one");
    }
    SDL_DisplayMode desktop{};
    if (width == 0) {
      width = 1280, height = 720;
      if (SDL_GetDesktopDisplayMode(0, &desktop) == 0) width = std::min(width, desktop.w), height = std::min(height, desktop.h);
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    window = SDL_CreateWindow("lanthorn", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (fullscreen ? static_cast<unsigned>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0U));
    if (window != nullptr) context = SDL_GL_CreateContext(window);
    if (context == nullptr) {
      const std::string reason = SDL_GetError();
      close();
      throw DisplayError("no window with OpenGL 3.3 can be opened: " + reason);
    }
  }
  ~Window() { close(); }
  void close() {
    if (context != nullptr) SDL_GL_DeleteContext(context);
    if (window != nullptr) SDL_DestroyWindow(window);
    context = nullptr, window = nullptr;
    SDL_Quit();
  }
};

// The scene that is shown, with the small ball that marks what is in the middle of the picture.
struct Shown {
  std::string name;
  Scene scene;
  Walk walk;
  Walk start;
  ObjectId camera, marker;
};

std::unique_ptr<Shown> show(const std::string& name, const Options& options, Pool& pool) {
  auto shown = std::make_unique<Shown>();
  shown->name = name;
  shown->scene = open_scene(name, options, true);
  Scene& scene = shown->scene;
  scene.use(&pool);
  if (!scene.view()) scene.set_view(scene.add_camera("camera", {}));
  shown->camera = scene.view();
  const Affine place = scene.world(shown->camera);
  scene.set_parent(shown->camera, {});
  const Vec3 forward = normalize(place.z, {0, 0, 1});
  shown->walk.position = place.origin;
  shown->walk.yaw = degrees(std::atan2(forward.x, forward.z));
  shown->walk.pitch = degrees(std::asin(clamp(-forward.y, -1, 1)));
  shown->start = shown->walk;
  Shape ball;
  ball.kind = "sphere";
  ball.detail = 8;
  std::string unused = "marker";
  while (scene.find_mesh(unused)) unused += "+";
  Material white;
  white.lit = false;
  const MeshId mesh = scene.add_shape(unused, ball);
  scene.replace_mesh(mesh, scene.mesh(mesh).mesh, {white});
  Model model;
  model.mesh = mesh;
  model.throws_shadow = false;
  shown->marker = scene.add_model(unused, model);
  return shown;
}

void place_marker(Shown& shown) {
  Scene& scene = shown.scene;
  scene.set_visible(shown.marker, false);
  RayOptions options;
  options.longest = 500;
  const auto hit = scene.nearest({shown.walk.position, shown.walk.rotation() * Vec3{0, 0, 1}}, options);
  if (!hit) return;
  const float size = hit->distance * 0.006F;
  scene.set_placement(shown.marker, {hit->position, {}, {size, size, size}});
  scene.set_visible(shown.marker, true);
}

std::string free_picture_name() {
  for (int i = 1;; ++i) {
    char name[32];
    std::snprintf(name, sizeof name, "lanthorn-%03d.png", i);
    struct stat info {};
    if (stat(name, &info) != 0) return name;
  }
}

}  // namespace

int run_view(const Options& options) {
  Pool pool(options.threads);
  const std::string first = options.files.empty() ? "rooms" : options.files[0];
  auto shown = show(first, options, pool);
  Window window(options.size ? options.size->first : 0, options.size ? options.size->second : 0, options.fullscreen);
  std::unique_ptr<Renderer> renderer;
  try {
    renderer = std::make_unique<Renderer>([](const char* name) { return SDL_GL_GetProcAddress(name); }, options.gl_check, reporter(options));
  } catch (const Error& error) {
    throw DisplayError(error.what());
  }
  bool vsync = options.vsync;
  std::string vsync_note;
  const auto set_vsync = [&]() {
    vsync_note.clear();
    if (SDL_GL_SetSwapInterval(vsync ? 1 : 0) != 0 && vsync) vsync = false, vsync_note = "vertical sync cannot be switched on";
  };
  set_vsync();
  bool captured = SDL_SetRelativeMouseMode(SDL_TRUE) == 0;

  RenderOptions render{options.shadows, options.ssao, options.occlusion, false, false, {}};
  bool running = true, moving = true, help = false, save = false;
  std::string message = vsync_note;
  Uint64 message_end = SDL_GetPerformanceCounter() + SDL_GetPerformanceFrequency() * 2;
  std::set<SDL_Scancode> held, tapped;
  Uint64 last = SDL_GetPerformanceCounter();
  const auto frequency = static_cast<double>(SDL_GetPerformanceFrequency());
  double frame_ms = 16, sum[5] = {}, most[5] = {};
  long frames = 0;
  StatsFile stats_file(options.stats);
  FrameStats stats;

  const auto say = [&](const std::string& text) {
    message = text;
    message_end = SDL_GetPerformanceCounter() + SDL_GetPerformanceFrequency() * 2;
  };
  const auto on_off = [](bool value) { return std::string(value ? "on" : "off"); };

  while (running) {
    tapped.clear();
    float mouse_x = 0, mouse_y = 0;
    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
      if (event.type == SDL_QUIT) running = false;
      if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) held.clear();
      if (event.type == SDL_MOUSEMOTION && captured) mouse_x += static_cast<float>(event.motion.xrel), mouse_y += static_cast<float>(event.motion.yrel);
      if (event.type == SDL_KEYUP) held.erase(event.key.keysym.scancode);
      if (event.type != SDL_KEYDOWN) continue;
      const SDL_Scancode code = event.key.keysym.scancode;
      held.insert(code);
      tapped.insert(code);
      if (event.key.repeat != 0) continue;
      const SDL_Keycode key = event.key.keysym.sym;
      if (key == SDLK_ESCAPE) running = false;
      else if (key == SDLK_F1 || key == SDLK_F2 || key == SDLK_F3) {
        const std::string name = builtin_kinds()[key == SDLK_F1 ? 0 : key == SDLK_F2 ? 1 : 2];
        auto next = show(name, options, pool);
        renderer->reset();
        shown = std::move(next);
        say("scene " + name);
      } else if (key == SDLK_SPACE) moving = !moving, say("movement " + on_off(moving));
      else if (key == SDLK_1) {
        render.shadows = static_cast<Shadows>((static_cast<int>(render.shadows) + 1) % 3);
        say(std::string("shadows ") + name_of(render.shadows));
      } else if (key == SDLK_2) render.ambient_occlusion = !render.ambient_occlusion, say("ambient occlusion " + on_off(render.ambient_occlusion));
      else if (key == SDLK_3) render.occlusion_culling = !render.occlusion_culling, say("occlusion culling " + on_off(render.occlusion_culling));
      else if (key == SDLK_4) render.show_boxes = !render.show_boxes, say("boxes " + on_off(render.show_boxes));
      else if (key == SDLK_5) render.show_shadow_maps = !render.show_shadow_maps, say("shadow maps " + on_off(render.show_shadow_maps));
      else if (key == SDLK_h) help = !help;
      else if (key == SDLK_p) save = true;
      else if (key == SDLK_r) shown->walk = shown->start, say("start view");
      else if (key == SDLK_f) {
        const bool full = (SDL_GetWindowFlags(window.window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
        SDL_SetWindowFullscreen(window.window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        say("full screen " + on_off(!full));
      } else if (key == SDLK_v) {
        vsync = !vsync;
        set_vsync();
        say(vsync_note.empty() ? "vertical sync " + on_off(vsync) : vsync_note);
      } else if (key == SDLK_TAB) {
        captured = !captured;
        SDL_SetRelativeMouseMode(captured ? SDL_TRUE : SDL_FALSE);
        say("mouse " + std::string(captured ? "captured" : "free"));
      } else if (key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_KP_PLUS || key == SDLK_MINUS || key == SDLK_KP_MINUS) {
        const bool less = key == SDLK_MINUS || key == SDLK_KP_MINUS;
        shown->walk.speed = clamp(shown->walk.speed * (less ? 0.8F : 1.25F), 0.1F, 500);
        say("speed " + std::to_string(shown->walk.speed).substr(0, 5));
      }
    }

    const Uint64 now = SDL_GetPerformanceCounter();
    const double seconds = static_cast<double>(now - last) / frequency;
    last = now;
    frame_ms += (seconds * 1000 - frame_ms) * 0.1;
    const auto down = [&](SDL_Scancode a) { return held.count(a) != 0 || tapped.count(a) != 0 ? 1 : 0; };
    Walk& walk = shown->walk;
    walk.look(mouse_x, mouse_y);
    walk.move(down(SDL_SCANCODE_W) - down(SDL_SCANCODE_S), down(SDL_SCANCODE_D) - down(SDL_SCANCODE_A),
              std::min(down(SDL_SCANCODE_E) + down(SDL_SCANCODE_PAGEUP), 1) - std::min(down(SDL_SCANCODE_Q) + down(SDL_SCANCODE_PAGEDOWN), 1),
              down(SDL_SCANCODE_LSHIFT) + down(SDL_SCANCODE_RSHIFT) != 0, static_cast<float>(seconds), shown->scene.limits());
    Scene& scene = shown->scene;
    if (moving && frames != 0) scene.advance(std::min(seconds, 0.1));
    if (!scene.exists(shown->camera)) break;
    scene.set_position(shown->camera, walk.position);
    scene.set_rotation(shown->camera, walk.rotation());
    place_marker(*shown);

    int width = 0, height = 0;
    SDL_GL_GetDrawableSize(window.window, &width, &height);
    render.text.clear();
    if (help) {
      char line[160];
      std::snprintf(line, sizeof line, "%s  %.0f fps  cpu %.1f ms", shown->name.c_str(), 1000 / std::max(frame_ms, 0.001),
                    stats.collect_ms + stats.sort_ms + stats.shadow_ms + stats.picture_ms);
      render.text.emplace_back(line);
      std::snprintf(line, sizeof line, "objects %zu seen %zu drawn %zu hidden %zu", stats.objects, stats.seen, stats.drawn, stats.occluded);
      render.text.emplace_back(line);
      std::snprintf(line, sizeof line, "draw calls %zu  triangles %zu", stats.draw_calls, stats.triangles);
      render.text.emplace_back(line);
      std::snprintf(line, sizeof line, "lights %zu  shadow maps %zu drawn %zu kept", stats.lights, stats.maps_drawn, stats.maps_kept);
      render.text.emplace_back(line);
      render.text.push_back("1 shadows " + std::string(name_of(render.shadows)) + "  2 occlusion " + on_off(render.ambient_occlusion) + "  3 culling " +
                            on_off(render.occlusion_culling));
      render.text.push_back("4 boxes " + on_off(render.show_boxes) + "  5 maps " + on_off(render.show_shadow_maps) + "  v sync " + on_off(vsync) + "  space " + on_off(moving));
      render.text.emplace_back("wasd e q shift mouse  f1-f3 scenes  r p f tab +/- h esc");
    }
    if (now < message_end && !message.empty()) render.text.push_back(message);
    if (width > 0 && height > 0) {
      stats = renderer->draw(scene, shown->camera, width, height, render, 0, &pool);
      if (save) {
        save = false;
        // Without the lines on the screen.
        RenderOptions clean = render;
        clean.text.clear();
        const std::string path = free_picture_name();
        try {
          write_file(path, write_png(renderer->capture(scene, shown->camera, width, height, clean, nullptr, &pool)));
          std::cout << "saved " << path << "\n";
          say("saved " + path);
        } catch (const FileError& error) {
          std::cerr << "lanthorn: " << error.what() << "\n";
          say("the picture cannot be saved");
        }
      }
      SDL_GL_SwapWindow(window.window);
    }
    ++frames;
    const double phases[5] = {seconds * 1000, stats.collect_ms, stats.sort_ms, stats.shadow_ms, stats.picture_ms};
    for (int i = 0; i < 5; ++i) sum[i] += phases[i], most[i] = std::max(most[i], phases[i]);
    stats_file.add(frames, seconds * 1000, stats);
    if (options.frames != 0 && frames >= options.frames) running = false;
  }
  if (options.verbose != 0) {
    const char* names[5] = {"frame", "collecting", "sorting", "shadow maps", "picture"};
    std::printf("%ld frames\n%-12s %10s %10s\n", frames, "phase", "average ms", "maximum ms");
    for (int i = 0; i < 5; ++i) std::printf("%-12s %10.2f %10.2f\n", names[i], sum[i] / static_cast<double>(std::max(frames, 1L)), most[i]);
  }
  stats_file.close();
  renderer.reset();
  return 0;
}

}  // namespace lanthorn::app

#endif
