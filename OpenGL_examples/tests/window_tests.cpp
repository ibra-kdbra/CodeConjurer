// The examples in real windows on a virtual screen (started by xvfb-run). The tests act as the user and
// as the window manager: they press keys, move the mouse and change the size of the window.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/glm.hpp>
#include <memory>

#include "start.h"
// The macros of these files (None, Bool, ...) would disturb the ones above.
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

namespace {

using Clock = std::chrono::steady_clock;

class Desktop {
 public:
  Desktop() : display_(XOpenDisplay(nullptr)) {
    // Windows of a program that has just ended give errors, which do not matter here.
    XSetErrorHandler([](Display*, XErrorEvent*) { return 0; });
  }
  ~Desktop() {
    if (display_) XCloseDisplay(display_);
  }
  operator Display*() const { return display_; }

  ::Window find(const std::string& title) const {
    ::Window root, parent, *children = nullptr, found = 0;
    unsigned count = 0;
    if (!XQueryTree(display_, DefaultRootWindow(display_), &root, &parent, &children, &count)) return 0;
    for (unsigned i = 0; i < count; ++i) {
      char* name = nullptr;
      if (XFetchName(display_, children[i], &name) && name && title == name) found = children[i];
      if (name) XFree(name);
    }
    if (children) XFree(children);
    return found;
  }

 private:
  Display* display_;
};

Desktop* screen = nullptr;

// An example in its window.
class Session {
 public:
  explicit Session(const std::string& name, std::vector<std::string> arguments = {}, const Where& where = {})
      : name_(name) {
    arguments.push_back("--no-vsync");
    program_ = std::make_unique<Running>(programOf(name), arguments, where);
    until([&] { return (window_ = screen->find(name)) != 0 && mapped(); });
    if (!window_) return;
    // Without a window manager nobody gives the window the focus.
    XSetInputFocus(*screen, window_, RevertToPointerRoot, CurrentTime);
    XSync(*screen, False);
  }

  bool opened() const { return window_ != 0; }
  Running& program() { return *program_; }

  bool until(const std::function<bool()>& reached, double seconds = 40) {
    const auto end = Clock::now() + std::chrono::duration<double>(seconds);
    while (!reached()) {
      if (Clock::now() > end || !program_->running()) return false;
      usleep(20000);
    }
    return true;
  }
  static void rest(double seconds) { usleep(useconds_t(seconds * 1e6)); }

  void down(KeySym key) { sendKey(key, true); }
  void up(KeySym key) { sendKey(key, false); }
  void press(KeySym key) {
    down(key);
    up(key);
  }
  void size(unsigned width, unsigned height) {
    XResizeWindow(*screen, window_, width, height);
    XSync(*screen, False);
  }
  void drag(int fromX, int fromY, int toX, int toY) {
    move(fromX, fromY);
    button(Button1, true, fromX, fromY);
    for (int i = 1; i <= 8; ++i) move(fromX + (toX - fromX) * i / 8, fromY + (toY - fromY) * i / 8);
    button(Button1, false, toX, toY);
  }
  void wheel(int turns) {
    for (int i = 0; i < std::abs(turns); ++i) {
      button(turns > 0 ? Button4 : Button5, true, 10, 10);
      button(turns > 0 ? Button4 : Button5, false, 10, 10);
    }
  }
  void loseFocus() {
    XSetInputFocus(*screen, DefaultRootWindow(static_cast<Display*>(*screen)), RevertToNone, CurrentTime);
    XSync(*screen, False);
  }

  // What the screen shows of the window.
  kit::Image picture() const {
    XWindowAttributes a;
    if (!XGetWindowAttributes(*screen, window_, &a)) return kit::Image(1, 1);
    XImage* seen = XGetImage(*screen, window_, 0, 0, unsigned(a.width), unsigned(a.height), AllPlanes, ZPixmap);
    if (!seen) return kit::Image(1, 1);
    kit::Image image(a.width, a.height);
    for (int y = 0; y < a.height; ++y)
      for (int x = 0; x < a.width; ++x) {
        const unsigned long value = XGetPixel(seen, x, y);
        uint8_t* p = image.at(x, y);
        p[0] = uint8_t(value >> 16);
        p[1] = uint8_t(value >> 8);
        p[2] = uint8_t(value);
        p[3] = 255;
      }
    XDestroyImage(seen);
    return image;
  }

  // Asks as a window manager does when its close button is used.
  void askToClose() {
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = window_;
    event.xclient.message_type = XInternAtom(*screen, "WM_PROTOCOLS", False);
    event.xclient.format = 32;
    event.xclient.data.l[0] = long(XInternAtom(*screen, "WM_DELETE_WINDOW", False));
    XSendEvent(*screen, window_, False, NoEventMask, &event);
    XSync(*screen, False);
  }

  Finished end() {
    press(XK_Escape);
    return program_->wait(60);
  }

 private:
  bool mapped() const {
    XWindowAttributes a;
    return XGetWindowAttributes(*screen, window_, &a) && a.map_state == IsViewable;
  }
  template <typename T>
  void fill(T& event, int type) {
    // GLFW takes a key with the time of the one before for a repetition; so every event is later.
    static Time time = 1000;
    event.type = type;
    event.display = *screen;
    event.window = window_;
    event.root = DefaultRootWindow(static_cast<Display*>(*screen));
    event.time = time += 20;
    event.same_screen = True;
  }
  void sendKey(KeySym key, bool pressed) {
    XEvent event{};
    fill(event.xkey, pressed ? KeyPress : KeyRelease);
    event.xkey.keycode = XKeysymToKeycode(*screen, key);
    send(event, pressed ? KeyPressMask : KeyReleaseMask);
  }
  void button(unsigned number, bool pressed, int x, int y) {
    XEvent event{};
    fill(event.xbutton, pressed ? ButtonPress : ButtonRelease);
    event.xbutton.button = number;
    event.xbutton.x = x;
    event.xbutton.y = y;
    send(event, pressed ? ButtonPressMask : ButtonReleaseMask);
  }
  void move(int x, int y) {
    XWarpPointer(*screen, 0, window_, 0, 0, 0, 0, x, y);
    XSync(*screen, False);
    rest(0.03);  // the X server sends its own events a little later than those of send()
  }
  void send(XEvent& event, long mask) {
    XSendEvent(*screen, window_, True, mask, &event);
    XSync(*screen, False);
  }

  std::string name_;
  std::unique_ptr<Running> program_;
  ::Window window_ = 0;
};

float difference(const kit::Image& a, const kit::Image& b, int top = 0, int bottom = 0) {
  if (a.width != b.width || a.height != b.height) return 1;
  double sum = 0;
  for (int y = top; y < a.height - bottom; ++y)
    for (int x = 0; x < a.width; ++x)
      for (int i = 0; i < 3; ++i) sum += std::abs(a.at(x, y)[i] - b.at(x, y)[i]);
  return float(sum / 255 / 3 / a.width / (a.height - top - bottom));
}

// Number out of the texts in /proc/PID/status, for example the threads or the memory in kB.
long statusOf(pid_t pid, const std::string& name) {
  std::ifstream in("/proc/" + std::to_string(pid) + "/status");
  for (std::string line; std::getline(in, line);)
    if (line.rfind(name + ":", 0) == 0) return std::stol(line.substr(name.size() + 1));
  return -1;
}

struct WindowTest : testing::Test {
  void SetUp() override {
    if (!*screen) GTEST_SKIP() << "no X server; the tests are meant to be started by xvfb-run";
  }
};
#define NEEDS(name) \
  if (programOf(name).empty()) GTEST_SKIP() << name << " was not built"

struct EveryExample : WindowTest, testing::WithParamInterface<std::string> {};

TEST_P(EveryExample, TakesAllKeysAndSizes) {
  Session session(GetParam(), {"--size", "240x135", "--debug"});
  ASSERT_TRUE(session.opened()) << session.program().wait(1).err;
  for (const KeyLine& key : ownKeys(GetParam())) {
    const std::string name = key.key == "+" ? "plus" : key.key == "-" ? "minus" : key.key.size() == 1 ? std::string(1, char(std::tolower(key.key[0]))) : key.key;
    session.press(XStringToKeysym(name.c_str()));
  }
  for (const KeySym key : {XK_w, XK_a, XK_s, XK_d, XK_i, XK_j, XK_k, XK_l, XK_Left, XK_Up, XK_Next, XK_Prior, XK_Shift_L, XK_Home, XK_F1, XK_F2, XK_F3, XK_F5, XK_F1})
    session.press(key);
  session.drag(20, 20, 90, 60);
  session.wheel(3);
  session.wheel(-5);
  for (const auto& [width, height] : {std::pair{200u, 150u}, {1u, 1u}, {1000u, 900u}, {200u, 150u}}) {
    session.size(width, height);
    Session::rest(0.15);
    ASSERT_TRUE(session.program().running()) << width << "x" << height << ": " << session.program().wait(1).err;
  }
  // The picture has to reach all four corners of the changed window; before that they are black. Which
  // colours are right is known from the other pictures: here only an empty window would be wrong.
  EXPECT_TRUE(session.until([&] {
    const kit::Image image = session.picture();
    return image.width == 200 && image.height == 150 && difference(image, kit::Image(200, 150)) > 0.001f;
  }));
  const Finished result = session.end();
  EXPECT_EQ(result.status, 0) << result.err;
  EXPECT_EQ(result.err, "");
}

std::string nameOf(const testing::TestParamInfo<std::string>& info) { return info.param; }
INSTANTIATE_TEST_SUITE_P(Examples, EveryExample, testing::ValuesIn(names()), nameOf);

struct Behaviour : WindowTest {};

TEST_F(Behaviour, WindowShowsThePictureOfRender) {
  // All of it, in its size, the right way round: compared for a scene that stands still.
  NEEDS("mouse_control");
  const std::string file = scratch() / "render.png";
  Session session("mouse_control", {"--size", "320x200"});
  ASSERT_TRUE(session.opened());
  for (const glm::uvec2 size : {glm::uvec2(320, 200), glm::uvec2(501, 377), glm::uvec2(97, 300)}) {
    const unsigned width = size.x, height = size.y;
    session.size(width, height);
    ASSERT_EQ(start(programOf("mouse_control"), {"--render", file, "--size", std::to_string(width) + "x" + std::to_string(height)}).status, 0);
    const kit::Image wanted = kit::readImage(file);
    // The line about the mode covers the lower edge during the first seconds.
    EXPECT_TRUE(session.until([&] { return difference(session.picture(), wanted, 0, int(height) / 5) < 0.002f; }, 8)) << width << "x" << height;
  }
  EXPECT_EQ(session.end().status, 0);
}

TEST_F(Behaviour, SpaceStopsAndGoesOn) {
  NEEDS("rotating_cube");
  Session session("rotating_cube", {"--size", "160x90"});
  ASSERT_TRUE(session.opened());
  Session::rest(0.5);
  session.press(XK_space);
  Session::rest(4.5);  // until the line about the mode is gone
  const kit::Image one = session.picture();
  Session::rest(0.5);
  EXPECT_EQ(one.rgba, session.picture().rgba);
  session.press(XK_space);
  EXPECT_TRUE(session.until([&] { return difference(one, session.picture(), 0, 30) > 0.01f; }, 10));
  EXPECT_EQ(session.end().status, 0);
}

TEST_F(Behaviour, MouseTurnsTheScene) {
  NEEDS("mouse_control");
  Session session("mouse_control", {"--size", "200x200"});
  ASSERT_TRUE(session.opened());
  Session::rest(4);
  const kit::Image before = session.picture();
  // Once around: 200 pixels are half a turn.
  session.drag(190, 100, 90, 100);
  EXPECT_TRUE(session.until([&] { return difference(before, session.picture()) > 0.008f; }, 10));
  for (int i = 0; i < 3; ++i) session.drag(190, 100, 90, 100);
  EXPECT_TRUE(session.until([&] { return difference(before, session.picture()) < 0.004f; }, 10));
  session.wheel(6);
  EXPECT_TRUE(session.until([&] { return difference(before, session.picture()) > 0.008f; }, 10));
  session.press(XK_Home);
  EXPECT_TRUE(session.until([&] { return difference(before, session.picture()) < 0.004f; }, 10));
  EXPECT_EQ(session.end().status, 0);
}

TEST_F(Behaviour, KeyIsReleasedWhenTheWindowLosesTheFocus) {
  NEEDS("bumpmapping");
  Session session("bumpmapping", {"--size", "160x90", "--mode", "B"});
  ASSERT_TRUE(session.opened());
  Session::rest(4);
  session.down(XK_l);
  const kit::Image before = session.picture();
  EXPECT_TRUE(session.until([&] { return difference(before, session.picture()) > 0.01f; }, 10));
  session.loseFocus();
  Session::rest(0.5);
  const kit::Image after = session.picture();
  Session::rest(0.7);
  EXPECT_LT(difference(after, session.picture()), 1e-4f) << "the camera goes on turning";
  EXPECT_EQ(session.end().status, 0);
}

TEST_F(Behaviour, ShadersCanBeChangedWhileItRuns) {
  NEEDS("triangle");
  const std::filesystem::path folder = scratch() / "live";
  std::filesystem::create_directories(folder);
  auto write = [&](const std::string& body) { std::ofstream(folder / "triangle.frag") << "#version 330 core\nin vec3 blended;\nout vec4 colour;\nvoid main() { " << body << " }\n"; };
  write("colour = vec4(blended, 1);");
  Session session("triangle", {"--size", "120x120", "--shaders", folder});
  ASSERT_TRUE(session.opened());
  auto middle = [&] {
    const kit::Image image = session.picture();
    const uint8_t* p = image.at(image.width / 2, image.height / 2);
    return glm::ivec3(p[0], p[1], p[2]);
  };
  EXPECT_TRUE(session.until([&] { return std::abs(middle().r - middle().b) < 12 && middle().r > 60; }, 10));
  write("colour = vec4(1, 1, 0, 1);");
  session.press(XK_F5);
  EXPECT_TRUE(session.until([&] { return middle() == glm::ivec3(255, 255, 0); }, 10));
  write("colour = nonsense;");
  session.press(XK_F5);
  Session::rest(1);
  EXPECT_EQ(middle(), glm::ivec3(255, 255, 0)) << "the last good shaders stay";
  write("colour = vec4(0, 1, 1, 1);");
  session.press(XK_F5);
  EXPECT_TRUE(session.until([&] { return middle() == glm::ivec3(0, 255, 255); }, 10));
  const Finished result = session.end();
  EXPECT_EQ(result.status, 0);
  EXPECT_NE(result.err.find("triangle.frag:4: "), std::string::npos) << result.err;
}

TEST_F(Behaviour, SavesPictures) {
  NEEDS("triangle");
  const std::filesystem::path folder = scratch() / "saved";
  std::filesystem::create_directories(folder);
  Session session("triangle", {"--size", "100x80"}, {folder});
  ASSERT_TRUE(session.opened());
  for (const char* file : {"triangle-1.png", "triangle-2.png"}) {
    session.press(XK_F12);
    EXPECT_TRUE(session.until([&] { return std::filesystem::exists(folder / file); }, 10)) << file;
  }
  EXPECT_EQ(session.end().status, 0);
  const kit::Image image = kit::readImage(folder / "triangle-1.png");
  EXPECT_EQ(image.width, 100);
  EXPECT_EQ(image.height, 80);
}

TEST_F(Behaviour, SavingCanFail) {
  // Root may write everywhere; so the working directory is one that is gone.
  NEEDS("triangle");
  const std::filesystem::path folder = scratch() / "gone";
  std::filesystem::create_directories(folder);
  Session session("triangle", {"--size", "100x80"}, {folder});
  ASSERT_TRUE(session.opened());
  std::filesystem::remove_all(folder);
  session.press(XK_F12);
  Session::rest(2);
  EXPECT_TRUE(session.program().running());
  const Finished result = session.end();
  EXPECT_EQ(result.status, 0);
  EXPECT_NE(result.err.find("triangle-1.png"), std::string::npos) << result.err;
}

TEST_F(Behaviour, EndsWhenTheWindowIsClosed) {
  NEEDS("sphere_light");
  Session session("sphere_light", {"--size", "100x80"});
  ASSERT_TRUE(session.opened());
  session.askToClose();
  EXPECT_EQ(session.program().wait(20).status, 0);
}

TEST_F(Behaviour, FullscreenFillsTheScreen) {
  NEEDS("triangle");
  Session session("triangle", {"--fullscreen"});
  ASSERT_TRUE(session.opened());
  Display* display = *screen;
  EXPECT_TRUE(session.until([&] {
    const kit::Image image = session.picture();
    return image.width == DisplayWidth(display, 0) && image.height == DisplayHeight(display, 0) && image.at(5, 5)[2] > 20;
  }, 15));
  EXPECT_EQ(session.end().status, 0);
}

TEST_F(Behaviour, CountsFrames) {
  NEEDS("triangle");
  const Finished result = start(programOf("triangle"), {"--size", "64x64", "--no-vsync", "--frames", "25"});
  EXPECT_EQ(result.status, 0) << result.err;
  EXPECT_EQ(result.out.rfind("25 pictures, ", 0), 0u) << result.out;
}

TEST_F(Behaviour, OldDriverGivesTheMessage) {
  NEEDS("triangle");
  const Finished result = start(programOf("triangle"), {"--frames", "1"}, {"", {{"MESA_GL_VERSION_OVERRIDE", "3.2"}, {"MESA_GLSL_VERSION_OVERRIDE", "150"}}, {}});
  if (result.status == 0) GTEST_SKIP() << "this driver does not play an old one";
  EXPECT_EQ(result.status, 1);
  EXPECT_NE(result.err.find("OpenGL 3.3"), std::string::npos) << result.err;
}

struct Memory : WindowTest, testing::WithParamInterface<std::string> {};

TEST_P(Memory, StaysTheSameForTwoThousandPictures) {
  // Keys that make something new are pressed all the time; the camera of lod_terrain flies.
  Session session(GetParam(), {"--size", "32x24", "--frames", "2000", "--samples", "0"});
  ASSERT_TRUE(session.opened());
  const pid_t pid = session.program().pid();
  Session::rest(1.5);
  long before = 0, threads = 0, most = 0, last = 0;
  if (GetParam() == "lod_terrain") {
    session.down(XK_w);
    session.down(XK_Shift_L);
  }
  for (int round = 0; session.program().running(); ++round) {
    if (GetParam() == "tree" && round % 3 == 0) session.press(XK_r);
    if (GetParam() == "volumetric_clouds") session.press(round % 2 ? XK_n : XK_m);
    if (GetParam() == "lod_terrain" && round % 20 == 0) session.press(XK_Home);
    Session::rest(0.05);
    const long memory = statusOf(pid, "VmRSS"), now = statusOf(pid, "Threads");
    if (memory < 0 || now < 0) break;
    if (round == 20) {
      before = memory;
      threads = now;
    }
    if (round >= 20) {
      last = memory;
      most = std::max(most, now);
    }
  }
  const Finished result = session.program().wait(100);
  EXPECT_EQ(result.status, 0) << result.err;
  if (before == 0) GTEST_SKIP() << "the pictures came too fast to measure";
  EXPECT_LE(most, threads);
  EXPECT_LT(last, before + 40000) << "kB";  // trees differ in size
}

std::vector<std::string> longRunners() {
  std::vector<std::string> found;
  for (const char* name : {"volumetric_clouds", "tree", "lod_terrain"})
    if (!programOf(name).empty()) found.push_back(name);
  return found;
}
INSTANTIATE_TEST_SUITE_P(Examples, Memory, testing::ValuesIn(longRunners()), nameOf);
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(Memory);

}  // namespace

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  Desktop own;
  screen = &own;
  return RUN_ALL_TESTS();
}
