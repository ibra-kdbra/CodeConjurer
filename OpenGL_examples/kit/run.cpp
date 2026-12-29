#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>

#include "kit/context.h"
#include "kit/error.h"
#include "kit/example.h"
#include "kit/overlay.h"
#include "kit/sources.h"

namespace kit {
namespace {

constexpr double kStep = 1.0 / 240;   // the scene moves on in steps of this length
constexpr double kLongest = 0.25;     // more is lost, so that a pause does not throw the scene around
constexpr double kStatusSeconds = 3;  // how long a change stays visible

// A folder given with --shaders goes before the files that are compiled in.
std::string loadShader(const std::string& name, const std::string& folder) {
  if (!folder.empty()) {
    std::ifstream in(std::filesystem::path(folder) / name);
    if (in) {
      std::ostringstream text;
      text << in.rdbuf();
      return text.str();
    }
  }
  for (const auto* sources : {&exampleShaders(), &sharedShaders()})
    for (const ShaderSource& source : *sources)
      if (name == source.name) return source.text;
  throw Error("there is no shader '" + name + "'");
}

// A mistyped folder must not go unnoticed.
void checkShaderFolder(const std::string& folder) {
  if (folder.empty()) return;
  std::error_code ignored;
  for (const ShaderSource& source : exampleShaders())
    if (std::filesystem::exists(std::filesystem::path(folder) / source.name, ignored)) return;
  throw Error("there are no shaders of this example in '" + folder + "'");
}

// Messages of the driver when --debug is given.
struct DriverMessages {
  std::string program;
  int serious = 0;

  static void APIENTRY receive(GLenum, GLenum type, GLuint, GLenum severity, GLsizei, const GLchar* text,
                               const void* user) {
    DriverMessages& self = *static_cast<DriverMessages*>(const_cast<void*>(user));
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;
    if (severity == GL_DEBUG_SEVERITY_HIGH || type == GL_DEBUG_TYPE_ERROR) ++self.serious;
    std::cerr << self.program << ": driver: " << text << "\n";
  }
  void listen() {
    GLint flags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    if (!(flags & GL_CONTEXT_FLAG_DEBUG_BIT) || !hasExtension("GL_KHR_debug")) return;
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(receive, this);
  }
};

// The example together with everything that moves it on: keys, camera, time.
class Session {
 public:
  Session(const About& about, Example& example, Controls& controls, const Settings& settings)
      : about_(about),
        example_(example),
        controls_(controls),
        start_(settings.view.value_or(about.view)),
        stage_([folder = settings.shaderFolder](const std::string& name) { return loadShader(name, folder); },
               settings.seed) {
    GLint most = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &most);
    samples_ = std::min(settings.samples.value_or(4), most);
    if (settings.samples && *settings.samples > most)
      std::cerr << about.name << ": this driver offers at most " << most << " samples per pixel\n";
    canvas_ = Target({GL_RGBA8}, true, samples_);
    finished_ = Target({GL_RGBA8}, false);

    Camera& camera = stage_.camera();
    camera.kind = about.camera;
    camera.speed = about.speed;
    camera.fieldOfView = about.fieldOfView;
    camera.nearPlane = about.nearPlane;
    camera.farPlane = about.farPlane;
    home();
    example_.load(stage_);
    for (const Key key : controls_.parseMode(settings.mode)) {
      press(key);
      release(key);
    }
    example_.guide(camera);
  }

  void press(Key key) {
    if (controls_.press(key)) {
      example_.guide(stage_.camera());
    } else if (key == Space) {
      paused_ = !paused_;
    } else if (key == Home) {
      home();
      example_.guide(stage_.camera());
    } else if (CameraKeys::knows(key, about_.camera)) {
      cameraKeys_.press(key);
    }
  }
  void release(Key key) {
    controls_.release(key);
    cameraKeys_.release(key);
  }
  void releaseAll() {
    controls_.releaseAll();
    cameraKeys_.releaseAll();
  }
  void drag(glm::vec2 way) {
    // Half a turn for the height of the window. The scene follows the mouse: an orbiting camera goes
    // the other way, a free one looks the other way.
    const float turn = about_.camera == Camera::Kind::Orbit ? 180.0f : -180.0f;
    if (about_.camera == Camera::Kind::Own) example_.drag(way);
    else stage_.camera().turn(way.x * turn, way.y * turn);
    example_.guide(stage_.camera());
  }
  void wheel(float turns) {
    if (about_.camera == Camera::Kind::Own) example_.wheel(turns);
    else stage_.camera().zoom(turns);
    example_.guide(stage_.camera());
  }

  void advance() {
    cameraKeys_.step(stage_.camera(), kStep);
    controls_.step(kStep);
    if (!paused_) example_.step(kStep);
    example_.guide(stage_.camera());
  }

  // Draws the picture and smooths it. Afterwards `finished` holds it.
  void draw(glm::ivec2 size) {
    canvas_.resize(size);
    finished_.resize(size);
    const Camera& camera = stage_.camera();
    Frame frame{canvas_, samples_, camera.viewFromWorld(), camera.clipFromView(float(size.x) / float(size.y)), {},
                camera.eye(), camera.nearPlane, camera.farPlane};
    frame.clipFromWorld = frame.clipFromView * frame.viewFromWorld;
    canvas_.use();
    glEnable(GL_DEPTH_TEST);
    glClearColor(about_.background.r, about_.background.g, about_.background.b, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    example_.draw(frame);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, canvas_.id());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, finished_.id());
    glBlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, finished_.id());
  }

  Image picture() const {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, finished_.id());
    return readPixels(finished_.size());
  }

  std::string status() const {
    std::string line = controls_.status();
    const std::string more = example_.status();
    if (!more.empty()) line += (line.empty() ? "" : ", ") + more;
    if (paused_) line += line.empty() ? "stopped" : ", stopped";
    return line.empty() ? about_.name : line;
  }

  Stage& stage() { return stage_; }

 private:
  void home() {
    stage_.camera().look(start_);
    example_.look(start_);
  }

  const About& about_;
  Example& example_;
  Controls& controls_;
  View start_;
  Stage stage_;
  CameraKeys cameraKeys_;
  int samples_ = 0;
  Target canvas_, finished_;
  bool paused_ = false;
};

std::string keyList(const About& about, const Controls& controls) {
  const std::string own = controls.list();
  return own + (own.empty() ? "" : "\n") + "Camera\n" + CameraKeys::list(about.camera, controls) +
         "\nAll examples\n"
         "  Space     stop / go on\n"
         "  F1        this list\n"
         "  F2        always show the mode\n"
         "  F3        pictures per second\n"
         "  F5        load the shaders again (with --shaders)\n"
         "  F12       save the picture\n"
         "  Escape    end\n";
}

std::string driverInfo() {
  auto text = [](GLenum name) { return std::string(reinterpret_cast<const char*>(glGetString(name))); };
  return "OpenGL " + text(GL_VERSION) + "\nShading language " + text(GL_SHADING_LANGUAGE_VERSION) + "\n" +
         text(GL_RENDERER) + "\n" + text(GL_VENDOR) + "\n";
}

void print(const std::string& text) {
  std::cout << text << std::flush;
  if (!std::cout) throw Error("cannot write to standard output");
}

void renderFile(const About& about, Example& example, Controls& controls, const Settings& settings) {
  Session session(about, example, controls, settings);
  for (long i = std::lround(settings.time.value_or(about.moment) / kStep); i > 0; --i) session.advance();
  session.draw(settings.size.value_or(glm::ivec2(1280, 720)));
  checkErrors("while drawing");
  writeImage(session.picture(), settings.render);
}

std::string freeName(const std::string& program) {
  for (int i = 1;; ++i) {
    const std::string name = program + "-" + std::to_string(i) + ".png";
    if (!std::filesystem::exists(name)) return name;
  }
}

void runWindow(Window& window, const About& about, Example& example, Controls& controls, const Settings& settings) {
  Session session(about, example, controls, settings);
  Overlay overlay(session.stage());
  for (long i = std::lround(settings.time.value_or(0) / kStep); i > 0; --i) session.advance();

  using Clock = std::chrono::steady_clock;
  auto seconds = [](Clock::duration d) { return std::chrono::duration<double>(d).count(); };
  auto last = Clock::now();
  auto noticeUntil = last + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(kStatusSeconds));
  std::string notice;  // empty: the mode
  auto announce = [&](std::string text, double duration = kStatusSeconds) {
    notice = std::move(text);
    noticeUntil = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(duration));
  };

  bool showKeys = false, showStatus = false, showStatistics = false;
  double pending = 0;
  long frames = 0, counted = 0;
  std::string statistics;
  auto countedSince = last;
  double measured = 0;
  bool idle = false;

  while (true) {
    bool save = false;
    for (const Event& event : window.poll(idle)) {
      switch (event.kind) {
        case Event::Kind::Press:
          if (event.key == Escape) {
            window.close();
          } else if (event.key == F1) {
            showKeys = !showKeys;
          } else if (event.key == F2) {
            showStatus = !showStatus;
          } else if (event.key == F3) {
            showStatistics = !showStatistics;
          } else if (event.key == F12) {
            save = true;
          } else if (event.key == F5) {
            if (settings.shaderFolder.empty()) {
              announce("F5 needs the option --shaders FOLDER");
              break;
            }
            try {
              session.stage().reloadPrograms();
              announce("shaders loaded again");
            } catch (const Error& error) {
              std::cerr << about.name << ": " << error.what() << std::endl;
              announce(error.what(), 10);
            }
          } else {
            const std::string before = session.status();
            session.press(event.key);
            if (controls.knows(event.key) || session.status() != before) announce("");
          }
          break;
        case Event::Kind::Release: session.release(event.key); break;
        case Event::Kind::Drag: session.drag(event.amount); break;
        case Event::Kind::Wheel: session.wheel(event.amount.y); break;
        case Event::Kind::LostFocus: session.releaseAll(); break;
      }
    }
    if (window.closed()) break;

    const glm::ivec2 size = window.pixels();
    idle = size.x < 1 || size.y < 1;
    if (idle) {
      last = Clock::now() + std::chrono::hours(1);  // the time of the pause does not count
      continue;
    }
    const auto now = Clock::now();
    if (last > now) last = now;
    pending += std::min(seconds(now - last), kLongest);
    last = now;
    for (; pending >= kStep; pending -= kStep) session.advance();

    session.draw(size);
    if (save) {
      try {
        const std::string name = freeName(about.name);
        writeImage(session.picture(), name);
        announce("saved " + name);
      } catch (const Error& error) {
        std::cerr << about.name << ": " << error.what() << std::endl;
        announce(error.what(), 10);
      }
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, size.x, size.y);
    if (now < noticeUntil && !notice.empty()) overlay.draw(size, Overlay::Place::Below, notice);
    else if (now < noticeUntil || showStatus) overlay.draw(size, Overlay::Place::Below, session.status());
    ++counted;
    if (const double span = seconds(now - countedSince); span >= 0.5) {
      char text[64];
      std::snprintf(text, sizeof text, "%.1f pictures per second, %.2f ms", double(counted) / span,
                    span * 1000 / double(counted));
      const std::string more = example.statistics();
      statistics = text + (more.empty() ? "" : "\n" + more);
      counted = 0;
      countedSince = now;
    }
    if (showKeys) overlay.draw(size, Overlay::Place::Above, keyList(about, controls));
    else if (showStatistics) overlay.draw(size, Overlay::Place::Above, statistics);
    window.show();
    measured += seconds(Clock::now() - now);
    ++frames;
    if (frames <= 3) checkErrors("while drawing");
    if (settings.frames && frames >= *settings.frames) break;
  }
  if (settings.frames && frames > 0) {
    char text[96];
    std::snprintf(text, sizeof text, "%ld pictures, %.2f ms each\n", frames, measured * 1000 / double(frames));
    print(text);
  }
  checkErrors("while drawing");
}

int start(const About& about, const std::function<std::unique_ptr<Example>()>& make, int argc, char** argv) {
  std::unique_ptr<Example> example = make();
  Controls controls;
  CommandLine line;
  example->bind(controls, line);
  const Settings settings = line.parse(std::vector<std::string>(argv + 1, argv + std::max(argc, 1)));
  controls.parseMode(settings.mode);  // a wrong key is reported before anything opens
  if (settings.help) return print(line.help(about.name, about.summary)), 0;
  if (settings.version) return print(std::string(about.name) + " 1.0\n"), 0;
  if (settings.keys) return print(keyList(about, controls)), 0;

  checkShaderFolder(settings.shaderFolder);
  ContextWish wish;
  wish.title = about.name;
  wish.major = about.major;
  wish.minor = about.minor;
  wish.debug = settings.debug;
  DriverMessages messages{about.name};

  // The context has to be made before the objects of the example and has to end after them.
  std::optional<Offscreen> offscreen;
  std::optional<Window> window;
  if (!settings.render.empty() || (settings.info && !displayAvailable())) {
    offscreen.emplace(wish);
  } else {
    Window::Wish large;
    static_cast<ContextWish&>(large) = wish;
    large.size = settings.size.value_or(large.size);
    large.sizeGiven = settings.size.has_value();
    large.fullscreen = settings.fullscreen;
    large.vsync = settings.vsync;
    large.visible = !settings.info;
    window.emplace(large);
  }
  std::unique_ptr<Example> inside = std::move(example);
  if (settings.debug) messages.listen();
  if (settings.info) return print(driverInfo()), 0;
  if (window) runWindow(*window, about, *inside, controls, settings);
  else renderFile(about, *inside, controls, settings);
  inside.reset();
  if (messages.serious > 0) throw Error("the driver reported " + std::to_string(messages.serious) + " errors");
  return 0;
}

}  // namespace

int run(const About& about, const std::function<std::unique_ptr<Example>()>& make, int argc, char** argv) {
  // A closed pipe and a file that reaches the largest size allowed become errors of write().
  std::signal(SIGPIPE, SIG_IGN);
  std::signal(SIGXFSZ, SIG_IGN);
  try {
    return start(about, make, argc, argv);
  } catch (const UsageError& error) {
    std::cerr << about.name << ": " << error.what() << "\n";
    return 2;
  } catch (const std::bad_alloc&) {
    std::cerr << about.name << ": not enough memory\n";
    return 1;
  } catch (const std::exception& error) {
    std::cerr << about.name << ": " << error.what() << "\n";
    return 1;
  }
}

}  // namespace kit
