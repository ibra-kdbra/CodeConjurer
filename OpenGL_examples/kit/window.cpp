#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "kit/context.h"
#include "kit/error.h"
#include "kit/gl.h"

namespace kit {
namespace {

std::string lastProblem;

void remember(int, const char* text) { lastProblem = text ? text : ""; }

// Starts GLFW and ends it again when the last owner is gone.
struct Library {
  Library() {
    glfwSetErrorCallback(remember);
    lastProblem.clear();
    running = glfwInit() == GLFW_TRUE;
  }
  ~Library() {
    if (running) glfwTerminate();
  }
  bool running = false;
};

void wishContext(const ContextWish& wish) {
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, wish.major);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, wish.minor);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
  glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, wish.debug ? GLFW_TRUE : GLFW_FALSE);
}

std::string offeredVersion() {
  glfwDefaultWindowHints();
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  GLFWwindow* window = glfwCreateWindow(16, 16, "", nullptr, nullptr);
  if (!window) return "";
  glfwMakeContextCurrent(window);
  const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
  const std::string text = version ? version : "";
  glfwDestroyWindow(window);
  return text;
}

}  // namespace

struct Window::State {
  Library library;
  GLFWwindow* window = nullptr;
  std::vector<Event> events;
  std::map<int, Key> down;  // what a key meant when it was pressed
  bool dragging = false;
  glm::dvec2 mouse{0};  // where it was seen last

  static State& of(GLFWwindow* window) { return *static_cast<State*>(glfwGetWindowUserPointer(window)); }

  static void onKey(GLFWwindow* window, int code, int scancode, int action, int) {
    State& state = of(window);
    if (action == GLFW_PRESS) {
      const Key key = keyFromLayout(code, glfwGetKeyName(code, scancode));
      if (key == 0) return;
      state.down[scancode] = key;
      state.events.push_back({Event::Kind::Press, key});
    } else if (action == GLFW_RELEASE) {
      const auto pressed = state.down.find(scancode);
      if (pressed == state.down.end()) return;
      state.events.push_back({Event::Kind::Release, pressed->second});
      state.down.erase(pressed);
    }
  }
  static void onFocus(GLFWwindow* window, int focused) {
    if (focused) return;
    of(window).down.clear();
    of(window).dragging = false;
    of(window).events.push_back({Event::Kind::LostFocus});
  }
  static void onButton(GLFWwindow* window, int button, int action, int) {
    if (button != GLFW_MOUSE_BUTTON_LEFT) return;
    of(window).dragging = action == GLFW_PRESS;
  }
  static void onMove(GLFWwindow* window, double x, double y) {
    State& state = of(window);
    const glm::dvec2 way = glm::dvec2(x, y) - state.mouse;
    state.mouse = {x, y};
    if (!state.dragging) return;
    int width = 0, height = 0;
    glfwGetWindowSize(window, &width, &height);
    if (height > 0) state.events.push_back({Event::Kind::Drag, 0, glm::vec2(way.x, -way.y) / float(height)});
  }
  static void onWheel(GLFWwindow* window, double x, double y) {
    of(window).events.push_back({Event::Kind::Wheel, 0, {float(x), float(y)}});
  }
};

Window::Window(const Wish& wish) : state_(std::make_unique<State>()) {
  if (!state_->library.running) throw Error("no display; use --render FILE to write a picture (" + lastProblem + ")");
  GLFWmonitor* monitor = glfwGetPrimaryMonitor();
  const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
  glm::ivec2 size = wish.size;
  if (wish.fullscreen && mode) {
    size = {mode->width, mode->height};
  } else if (!wish.sizeGiven && mode && mode->width > 0 && mode->height > 0) {
    const double shrink = std::min({1.0, 0.9 * mode->width / size.x, 0.9 * mode->height / size.y});
    size = glm::max(glm::ivec2(glm::dvec2(size) * shrink), glm::ivec2(16));
  }
  wishContext(wish);
  glfwWindowHint(GLFW_SAMPLES, 0);  // the picture is smoothed before it reaches the window
  glfwWindowHint(GLFW_VISIBLE, wish.visible ? GLFW_TRUE : GLFW_FALSE);
  GLFWwindow* window = glfwCreateWindow(size.x, size.y, wish.title.c_str(), wish.fullscreen ? monitor : nullptr, nullptr);
  if (!window) {
    const std::string problem = lastProblem, offered = offeredVersion();
    if (offered.empty()) throw Error("cannot open a window: " + problem);
    throw Error(needsVersion(wish, offered));
  }
  state_->window = window;
  glfwSetWindowUserPointer(window, state_.get());
  glfwSetKeyCallback(window, State::onKey);
  glfwSetWindowFocusCallback(window, State::onFocus);
  glfwSetMouseButtonCallback(window, State::onButton);
  glfwSetCursorPosCallback(window, State::onMove);
  glfwSetScrollCallback(window, State::onWheel);
  glfwGetCursorPos(window, &state_->mouse.x, &state_->mouse.y);
  glfwMakeContextCurrent(window);
  glfwSwapInterval(wish.vsync ? 1 : 0);
}

Window::~Window() {
  if (state_->window) glfwDestroyWindow(state_->window);
}

bool Window::closed() const { return glfwWindowShouldClose(state_->window); }
void Window::close() { glfwSetWindowShouldClose(state_->window, GLFW_TRUE); }
void Window::show() { glfwSwapBuffers(state_->window); }

std::vector<Event> Window::poll(bool wait) {
  if (wait) glfwWaitEvents();
  else glfwPollEvents();
  return std::exchange(state_->events, {});
}

glm::ivec2 Window::pixels() const {
  if (glfwGetWindowAttrib(state_->window, GLFW_ICONIFIED)) return {0, 0};
  glm::ivec2 size(0);
  glfwGetFramebufferSize(state_->window, &size.x, &size.y);
  return size;
}

bool displayAvailable() { return Library().running; }

Key keyFromLayout(int code, const char* name) {
  // Letters: what is printed on the key. Other alphabets give no Latin letter, then the place counts.
  if (name && name[0] && !name[1]) {
    const char c = name[0];
    if (c >= 'a' && c <= 'z') return c - 'a' + 'A';
    if (c >= 'A' && c <= 'Z') return c;
    if (c == '+' || c == '-') return c;
  }
  if (code >= GLFW_KEY_KP_0 && code <= GLFW_KEY_KP_9) return '0' + code - GLFW_KEY_KP_0;
  switch (code) {
    case GLFW_KEY_LEFT: return Left;
    case GLFW_KEY_RIGHT: return Right;
    case GLFW_KEY_UP: return Up;
    case GLFW_KEY_DOWN: return Down;
    case GLFW_KEY_PAGE_UP: return PageUp;
    case GLFW_KEY_PAGE_DOWN: return PageDown;
    case GLFW_KEY_HOME: return Home;
    case GLFW_KEY_LEFT_SHIFT: case GLFW_KEY_RIGHT_SHIFT: return Shift;
    case GLFW_KEY_F1: return F1;
    case GLFW_KEY_F2: return F2;
    case GLFW_KEY_F3: return F3;
    case GLFW_KEY_F5: return F5;
    case GLFW_KEY_F12: return F12;
    case GLFW_KEY_ESCAPE: return Escape;
    case GLFW_KEY_EQUAL: case GLFW_KEY_KP_ADD: return '+';
    case GLFW_KEY_KP_SUBTRACT: return '-';
    default: break;
  }
  // The codes of the letters, digits and signs are their characters on an American keyboard.
  return code >= GLFW_KEY_SPACE && code <= GLFW_KEY_Z ? code : 0;
}

}  // namespace kit
