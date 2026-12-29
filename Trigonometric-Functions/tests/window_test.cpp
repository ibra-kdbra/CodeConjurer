// Tests with a real window. They need a display, which can be a virtual one.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include <GLFW/glfw3.h>

#if defined(__linux__)
#include <dlfcn.h>
#endif

#include "helpers.hpp"
#include "trig/raster.hpp"
#include "window.hpp"

using namespace trig;
using window::Window;
using window::WindowOptions;

namespace {

/// Opens a window, or says why not and ends, so that ctest shows the test as skipped.
struct Stage {
    Window window;

    explicit Stage(const Settings& settings = {}, WindowOptions options = {}) : window(settings, options) {
        const std::string problem = window.open();
        if (!problem.empty()) {
            std::printf("SKIPPED: %s\n", problem.c_str());
            std::exit(77);
        }
        wait(0.05);
    }

    void wait(double seconds) {
        const double end = glfwGetTime() + seconds;
        while (glfwGetTime() < end) window.step(0.01);
    }

    /// Like a key of the real keyboard: the function that the window library calls.
    void key(int key, int modifiers = 0, bool repeat = false) {
        const GLFWkeyfun function = glfwSetKeyCallback(window.handle(), nullptr);
        glfwSetKeyCallback(window.handle(), function);
        const int scancode = glfwGetKeyScancode(key);
        function(window.handle(), key, scancode, GLFW_PRESS, modifiers);
        if (repeat) function(window.handle(), key, scancode, GLFW_REPEAT, modifiers);
        function(window.handle(), key, scancode, GLFW_RELEASE, modifiers);
    }

    /// Changes the size and waits until the window has got it.
    bool resize(int width, int height) {
        glfwSetWindowSize(window.handle(), width, height);
        const double end = glfwGetTime() + 5;
        while (glfwGetTime() < end) {
            window.step(0.01);
            int w = 0, h = 0;
            glfwGetFramebufferSize(window.handle(), &w, &h);
            if (w == width && h == height && window.shown().width() == width && window.shown().height() == height) return true;
        }
        return false;
    }

    /// The pointer of the display can be over the window, which then shows the values at this place.
    void movePointerAway() {
        window.session().leave();
        window.step(0.001);
    }

    /// What OpenGL has got for the window, row by row from the top.
    std::vector<std::uint8_t> pixels() {
        movePointerAway();
        int width = 0, height = 0;
        glfwGetFramebufferSize(window.handle(), &width, &height);
        const std::size_t row = static_cast<std::size_t>(width) * 4;
        std::vector<std::uint8_t> read(row * static_cast<std::size_t>(height)), turned(read.size());
        // The picture that is on the screen cannot be read with every driver, but the one that is about to be shown can.
        window.sendPicture();
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, read.data());
        for (std::size_t y = 0; y < static_cast<std::size_t>(height); ++y)
            std::copy_n(read.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(height) - 1 - y) * row), row,
                        turned.begin() + static_cast<std::ptrdiff_t>(y * row));
        return turned;
    }
};

/// The picture that --render makes.
Raster rendered(const Settings& settings, int width, int height) {
    Raster raster(width, height);
    raster.paint(Scene(settings, width, height, 1).picture(0));
    return raster;
}

int largestDifference(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    if (a.size() != b.size()) return 1000;
    int largest = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (i % 4 != 3) largest = std::max(largest, std::abs(a[i] - b[i]));
    return largest;
}

}  // namespace

TEST(window, is_on_the_screen) {
    Stage t;
    const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
    int x = 0, y = 0, width = 0, height = 0;
    glfwGetWindowPos(t.window.handle(), &x, &y);
    glfwGetWindowSize(t.window.handle(), &width, &height);
    std::printf("screen %dx%d, window %dx%d at %d,%d\n", mode->width, mode->height, width, height, x, y);
    CHECK(width <= 1280 && height <= 720);
    CHECK(width <= mode->width * 0.9 && height <= mode->height * 0.9);
    CHECK(x >= 0 && y >= 0 && x + width <= mode->width && y + height <= mode->height);
    CHECK(width == std::min(1280, static_cast<int>(mode->width * 0.9)));
}

TEST(window, shows_the_same_picture_as_the_file) {
    Settings settings = settingsFor({Function::Sin, Function::Tan});
    WindowOptions options;
    options.width = 500;
    options.height = 400;
    Stage t(settings, options);
    t.key(GLFW_KEY_G);  // the first key takes the hint away
    t.key(GLFW_KEY_G);
    t.wait(0.05);
    CHECK_EQUAL(largestDifference(t.pixels(), rendered(settings, 500, 400).pixels()), 0);
    CHECK_EQUAL(glGetError(), 0U);
}

TEST(window, every_key) {
    WindowOptions options;
    options.width = 480;
    options.height = 320;
    Stage t({}, options);
    const auto on = [&](Function f) { return t.window.session().settings().functions.has(f); };
    t.key(GLFW_KEY_S);
    CHECK(!on(Function::Sin));
    const std::pair<int, Function> letters[] = {{GLFW_KEY_S, Function::Sin},  {GLFW_KEY_C, Function::Cos},  {GLFW_KEY_T, Function::Tan},
                                                {GLFW_KEY_I, Function::Asin}, {GLFW_KEY_O, Function::Acos}, {GLFW_KEY_A, Function::Atan}};
    for (const auto& [key, function] : letters) {
        t.key(key, GLFW_MOD_SHIFT, true);  // a capital letter, and held for a while
        t.wait(0.02);
        CHECK(on(function));
        // The box of the legend has the colour of the curve while the function is on.
        const Layout layout = layOut(480, 320, 1, false);
        const Rect box = layout.entries[static_cast<std::size_t>(index(function))].area;
        const Colour colour = t.window.shown().at(static_cast<int>(box.x) + 11, static_cast<int>(box.y + box.height / 2) + 4);
        CHECK_EQUAL(difference(colour, paletteOf(Theme::Dark).curves[index(function)]), 0);
        t.key(key, GLFW_MOD_CAPS_LOCK);
        CHECK(!on(function));
        // Without its curve the box is empty, and its edge still tells the colour.
        t.wait(0.02);
        const Raster empty = t.window.shown();
        const int left = static_cast<int>(std::lround(box.x)), middle = static_cast<int>(box.y + box.height / 2);
        CHECK_EQUAL(difference(empty.at(left, middle), paletteOf(Theme::Dark).curves[index(function)]), 0);
        CHECK(difference(empty.at(left + 6, middle), paletteOf(Theme::Dark).curves[index(function)]) > 100);
        t.key(key, GLFW_MOD_CONTROL);  // belongs to the system
        CHECK(!on(function));
        t.key(key);
    }
    for (int key : {GLFW_KEY_M, GLFW_KEY_P, GLFW_KEY_SPACE, GLFW_KEY_M, GLFW_KEY_M, GLFW_KEY_U, GLFW_KEY_G, GLFW_KEY_LEFT, GLFW_KEY_RIGHT, GLFW_KEY_UP, GLFW_KEY_DOWN,
                    GLFW_KEY_EQUAL, GLFW_KEY_MINUS, GLFW_KEY_KP_ADD, GLFW_KEY_KP_SUBTRACT, GLFW_KEY_HOME, GLFW_KEY_0, GLFW_KEY_TAB, GLFW_KEY_COMMA, GLFW_KEY_PERIOD,
                    GLFW_KEY_H, GLFW_KEY_F1, GLFW_KEY_N}) {
        t.key(key);
        t.wait(0.01);
    }
    CHECK(t.window.session().settings().functions.empty());
    CHECK(t.window.step(0.01));
    t.key(GLFW_KEY_Q);
    CHECK(!t.window.step(0.01));
    CHECK_EQUAL(glGetError(), 0U);
}

TEST(window, plus_and_minus_of_the_number_pad) {
    WindowOptions options;
    options.width = options.height = 300;
    Stage t({}, options);
    const double width = t.window.session().settings().view.width;
    t.key(GLFW_KEY_KP_ADD);
    CHECK(t.window.session().settings().view.width < width);
    t.key(GLFW_KEY_KP_SUBTRACT);
    t.key(GLFW_KEY_KP_SUBTRACT);
    CHECK(t.window.session().settings().view.width > width);
}

TEST(window, picture_of_the_present_view) {
    const TemporaryDirectory place;
    const auto before = std::filesystem::current_path();
    std::filesystem::current_path(place.path());
    WindowOptions options;
    options.width = options.height = 300;
    Stage t({}, options);
    std::ofstream("TrigonometricFunctions-1.png") << "of somebody else";
    std::ofstream("TrigonometricFunctions-1.ppm") << "of somebody else";
    t.key(GLFW_KEY_F12);
    t.wait(0.05);
    CHECK(std::filesystem::exists("TrigonometricFunctions-2.png") || std::filesystem::exists("TrigonometricFunctions-2.ppm"));
    CHECK_EQUAL(contentOf("TrigonometricFunctions-1.png"), "of somebody else");
    CHECK(t.window.session().extras().message.find("TrigonometricFunctions-2") != std::string::npos);
    std::filesystem::current_path(before);
}

TEST(window, hundred_sizes) {
    WindowOptions options;
    options.width = 400;
    options.height = 300;
    Settings settings = settingsFor({Function::Cos, Function::Acos});
    Stage t(settings, options);
    t.key(GLFW_KEY_G);
    t.key(GLFW_KEY_G);
    Dice dice(8);
    for (int i = 0; i < 100; ++i) {
        const int width = i % 10 == 0 ? 1 : 1 + dice.below(500), height = i % 10 == 5 || i % 20 == 0 ? 1 : 1 + dice.below(400);
        glfwSetWindowSize(t.window.handle(), width, height);
        t.window.step(0.005);
    }
    CHECK(t.resize(1, 1));
    CHECK(t.resize(450, 350));
    t.movePointerAway();
    CHECK_EQUAL(largestDifference(t.window.shown().pixels(), rendered(settings, 450, 350).pixels()), 0);
    CHECK_EQUAL(largestDifference(t.pixels(), rendered(settings, 450, 350).pixels()), 0);
    CHECK_EQUAL(glGetError(), 0U);
}

TEST(window, draws_only_when_something_changes) {
    WindowOptions options;
    options.width = options.height = 300;
    Stage t({}, options);
    t.wait(0.3);
    const long long before = t.window.pictures();
    t.wait(0.5);
    CHECK_EQUAL(t.window.pictures(), before);
    t.key(GLFW_KEY_C);
    t.wait(0.1);
    CHECK_EQUAL(t.window.pictures(), before + 1);
    // An animation has many pictures, but not more than 60 in a second.
    t.key(GLFW_KEY_M);
    t.wait(0.1);
    const long long start = t.window.pictures();
    t.wait(1);
    const long long shown = t.window.pictures() - start;
    std::printf("%lld pictures in a second\n", shown);
    CHECK(shown >= 5 && shown <= 70);
    t.key(GLFW_KEY_P);
    t.wait(0.1);
    const long long paused = t.window.pictures();
    t.wait(0.3);
    CHECK_EQUAL(t.window.pictures(), paused);
}

TEST(window, minimised) {
    WindowOptions options;
    options.width = options.height = 300;
    Settings settings;
    settings.animation = Animation::Trace;
    Stage t(settings, options);
    // Without a window manager the request has no effect, and the window simply goes on.
    glfwIconifyWindow(t.window.handle());
    t.wait(0.2);
    if (glfwGetWindowAttrib(t.window.handle(), GLFW_ICONIFIED)) {
        const long long before = t.window.pictures();
        t.wait(0.3);
        CHECK_EQUAL(t.window.pictures(), before);
    }
    glfwRestoreWindow(t.window.handle());
    t.wait(0.1);
    CHECK_EQUAL(glGetError(), 0U);
}

int main(int argc, char** argv) {
#if defined(__linux__)
    // The leak checker looks at the end of the program, when the driver is unloaded and its parts have no names any more. So keep it.
    for (const char* name : {"libGL.so.1", "libGLX.so.0", "libGLX_mesa.so.0"}) dlopen(name, RTLD_LAZY | RTLD_NODELETE);
#endif
    return check::main(argc, argv);
}
