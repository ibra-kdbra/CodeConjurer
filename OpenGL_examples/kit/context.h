// The two places where OpenGL can live: a window, or no display at all.
#pragma once
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>

#include "kit/controls.h"

namespace kit {

struct ContextWish {
  std::string title;
  int major = 3, minor = 3;
  bool debug = false;
};

// Without a display and without a graphics card. Throws Error if the system has no way to do this.
class Offscreen {
 public:
  explicit Offscreen(const ContextWish& wish);
  ~Offscreen();
  Offscreen(const Offscreen&) = delete;
  Offscreen& operator=(const Offscreen&) = delete;

 private:
  void* display_ = nullptr;
  void* context_ = nullptr;
};

struct Event {
  enum class Kind { Press, Release, Drag, Wheel, LostFocus };
  Kind kind;
  Key key = 0;
  glm::vec2 amount{0};  // Drag: in heights of the window, y up; Wheel: y
};

class Window {
 public:
  struct Wish : ContextWish {
    glm::ivec2 size{1280, 720};
    bool sizeGiven = false;  // otherwise the size is limited to nine tenths of the screen
    bool fullscreen = false, vsync = true, visible = true;
  };
  explicit Window(const Wish& wish);
  ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  bool closed() const;
  void close();
  std::vector<Event> poll(bool wait);  // `wait`: sleep until something happens
  glm::ivec2 pixels() const;           // 0 x 0 while the window is minimised
  void show();                         // the finished picture

 private:
  struct State;
  std::unique_ptr<State> state_;
};

bool displayAvailable();

// The letter that the user's keyboard shows, for a key code of GLFW and the name that the layout gives it.
Key keyFromLayout(int code, const char* layoutName);

std::string needsVersion(const ContextWish& wish, const std::string& offered);

}  // namespace kit
