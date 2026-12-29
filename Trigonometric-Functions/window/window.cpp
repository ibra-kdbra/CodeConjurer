#include "window.hpp"

#include <algorithm>
#include <cmath>

#include <GLFW/glfw3.h>

#include "trig/export.hpp"
#include "trig/files.hpp"

namespace window {

using trig::KeyPress;
using trig::Scene;

namespace {

constexpr double pictureTime = 1.0 / 60;
constexpr int usualWidth = 1280;
constexpr int usualHeight = 720;
constexpr double partOfScreen = 0.9;

std::string glfwReason() {
    const char* text = nullptr;
    glfwGetError(&text);
    return text ? text : "unknown reason";
}

/// Letters are taken from the keyboard layout of the user, so that S is where S is printed. Layouts without Latin letters fall back to the
/// place of the key.
char32_t characterOf(int key, int scancode) {
    if (const char* name = glfwGetKeyName(key, scancode))
        if (name[0] > 0 && name[1] == 0) return static_cast<char32_t>(name[0]);
    return key >= GLFW_KEY_SPACE && key < 128 ? static_cast<char32_t>(key) : 0;
}

KeyPress::Special specialOf(int key) {
    using Special = KeyPress::Special;
    switch (key) {
        case GLFW_KEY_LEFT: return Special::Left;
        case GLFW_KEY_RIGHT: return Special::Right;
        case GLFW_KEY_UP: return Special::Up;
        case GLFW_KEY_DOWN: return Special::Down;
        case GLFW_KEY_HOME: return Special::Home;
        case GLFW_KEY_TAB: return Special::Tab;
        case GLFW_KEY_DELETE: return Special::Delete;
        case GLFW_KEY_ESCAPE: return Special::Escape;
        case GLFW_KEY_F1: return Special::F1;
        case GLFW_KEY_F12: return Special::F12;
        default: return Special::None;
    }
}

}  // namespace

Window::Window(const trig::Settings& settings, const WindowOptions& options) : session_(settings, options.time, 0), options_(options) {}

Window::~Window() {
    if (handle_) glfwDestroyWindow(handle_);
    if (started_) glfwTerminate();
}

Window& Window::of(GLFWwindow* handle) { return *static_cast<Window*>(glfwGetWindowUserPointer(handle)); }

std::string Window::open() {
    if (glfwInit() != GLFW_TRUE) return "there is no display (" + glfwReason() + "); --render writes a picture without one";
    started_ = true;

    // At most a part of the screen, and in its middle.
    int width = options_.width.value_or(usualWidth);
    int height = options_.height.value_or(usualHeight);
    int screenX = 0, screenY = 0, screenWidth = 0, screenHeight = 0;
    if (GLFWmonitor* monitor = glfwGetPrimaryMonitor()) glfwGetMonitorWorkarea(monitor, &screenX, &screenY, &screenWidth, &screenHeight);
    if (screenWidth > 0 && screenHeight > 0 && !options_.width) {
        width = std::min(width, static_cast<int>(screenWidth * partOfScreen));
        height = std::min(height, static_cast<int>(screenHeight * partOfScreen));
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_DEPTH_BITS, 0);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "TrigonometricFunctions");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "TrigonometricFunctions");
    handle_ = glfwCreateWindow(width, height, "Trigonometric Functions", nullptr, nullptr);
    if (!handle_) return "OpenGL is not available (" + glfwReason() + "); --render writes a picture without it";
    glfwSetWindowUserPointer(handle_, this);
    if (screenWidth > 0) glfwSetWindowPos(handle_, screenX + std::max(0, (screenWidth - width) / 2), screenY + std::max(0, (screenHeight - height) / 2));

    glfwSetKeyCallback(handle_, onKey);
    glfwSetCursorPosCallback(handle_, [](GLFWwindow* handle, double x, double y) {
        Window& self = of(handle);
        self.session_.movePointer(x * self.pixelsPerUnit_, y * self.pixelsPerUnit_, glfwGetTime());
    });
    glfwSetCursorEnterCallback(handle_, [](GLFWwindow* handle, int inside) {
        if (!inside) of(handle).session_.leave();
    });
    glfwSetMouseButtonCallback(handle_, [](GLFWwindow* handle, int button, int action, int) {
        if (button != GLFW_MOUSE_BUTTON_LEFT) return;
        Window& self = of(handle);
        double x = 0, y = 0;
        glfwGetCursorPos(handle, &x, &y);
        if (action == GLFW_PRESS)
            self.session_.press(x * self.pixelsPerUnit_, y * self.pixelsPerUnit_, glfwGetTime());
        else
            self.session_.release();
    });
    glfwSetScrollCallback(handle_, [](GLFWwindow* handle, double x, double y) {
        const auto held = [&](int left, int right) { return glfwGetKey(handle, left) == GLFW_PRESS || glfwGetKey(handle, right) == GLFW_PRESS; };
        // Some systems turn the wheel into a sideways one while Shift is held.
        of(handle).session_.wheel(y != 0 ? y : x, held(GLFW_KEY_LEFT_SHIFT, GLFW_KEY_RIGHT_SHIFT), held(GLFW_KEY_LEFT_CONTROL, GLFW_KEY_RIGHT_CONTROL));
    });
    glfwSetWindowFocusCallback(handle_, [](GLFWwindow* handle, int focused) {
        if (!focused) of(handle).session_.release();
    });
    // On some systems the loop of the program stands still while the window is being resized. The picture follows from here.
    glfwSetWindowRefreshCallback(handle_, [](GLFWwindow* handle) {
        Window& self = of(handle);
        self.size();
        self.stale_ = true;
        self.draw();
    });

    glfwMakeContextCurrent(handle_);
    if (glfwGetCurrentContext() != handle_) return "OpenGL is not available (" + glfwReason() + "); --render writes a picture without it";
    glfwSwapInterval(1);
    size();
    glfwShowWindow(handle_);
    draw();
    return "";
}

void Window::onKey(GLFWwindow* handle, int key, int scancode, int action, int modifiers) {
    if (action == GLFW_RELEASE) return;
    // Ctrl+S, Alt+Tab and the like are not meant for this program.
    if (modifiers & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER)) return;
    KeyPress press;
    press.special = specialOf(key);
    if (press.special == KeyPress::Special::None) press.character = characterOf(key, scancode);
    if (press.special == KeyPress::Special::None && press.character == 0) return;
    press.shift = (modifiers & GLFW_MOD_SHIFT) != 0;
    press.repeated = action == GLFW_REPEAT;
    of(handle).session_.key(press, glfwGetTime());
}

/// Finds out how many pixels there are and how large text has to be.
void Window::size() {
    int width = 0, height = 0, unitsWide = 0, unitsHigh = 0;
    glfwGetFramebufferSize(handle_, &width, &height);
    glfwGetWindowSize(handle_, &unitsWide, &unitsHigh);
    if (glfwGetWindowAttrib(handle_, GLFW_ICONIFIED)) width = height = 0;
    float scale = 1, other = 1;
    glfwGetWindowContentScale(handle_, &scale, &other);
    width_ = width;
    height_ = height;
    if (width_ <= 0 || height_ <= 0) return;
    pixelsPerUnit_ = unitsWide > 0 ? static_cast<double>(width) / unitsWide : 1;
    // Screens that are a little denser than usual do not need larger letters, which would not lie on whole pixels any more.
    scale_ = std::clamp(std::round(static_cast<double>(scale) * 4) / 4, 0.75, 8.0);
    if (scene_ && scene_->layout().scale == scale_ && shown_ && shown_->width() == width_ && shown_->height() == height_) return;
    session_.resize(width_, height_, scale_);
}

/// Paints everything that stays the same until the next change.
void Window::prepare() {
    scene_ = std::make_unique<Scene>(session_.settings(), width_, height_, scale_);
    const auto fresh = [&](std::unique_ptr<trig::Raster>& raster) {
        if (!raster || raster->width() != width_ || raster->height() != height_) raster = std::make_unique<trig::Raster>(width_, height_);
    };
    fresh(shown_);
    fresh(bright_);
    bright_->paint(scene_->still(Scene::Look::Bright));
    if (session_.settings().animation == trig::Animation::Trace) {
        fresh(faint_);
        faint_->paint(scene_->still(Scene::Look::Faint));
    } else {
        faint_.reset();
    }
}

void Window::draw() {
    if (width_ <= 0 || height_ <= 0) return;
    lastPicture_ = glfwGetTime();
    session_.takeChange();
    if (!scene_ || version_ != session_.version()) {
        prepare();
        version_ = session_.version();
    }
    const double time = session_.time(lastPicture_);
    shown_->join(*bright_, faint_ ? *faint_ : *bright_, scene_->border(time));
    shown_->paint(scene_->moving(time));
    shown_->paint(scene_->extras(session_.extras()));
    stale_ = false;
    ++pictures_;
    sendPicture();
    glfwSwapBuffers(handle_);
}

void Window::sendPicture() const {
    glViewport(0, 0, width_, height_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    // The first row of the picture is the uppermost one, so the rows go down from the upper edge.
    glRasterPos2f(-1, 1);
    glPixelZoom(1, -1);
    glDrawPixels(width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, shown_->pixels().data());
}

void Window::writePicture() {
    std::string error;
    const std::string ending = trig::canWritePng() ? ".png" : ".ppm";
    const auto path = trig::OutputFile::reserveName("TrigonometricFunctions-", ending, error);
    if (path.empty()) {
        session_.tell("No file can be made here: " + error);
        return;
    }
    bool written = false;
    if (width_ > 0 && height_ > 0) {
        const Scene scene(session_.settings(), width_, height_, scale_);
        trig::OutputFile file(path);
        written = trig::writePicture(scene.picture(session_.time(glfwGetTime())), trig::canWritePng() ? trig::PictureFormat::Png : trig::PictureFormat::Ppm,
                                     file, error);
        if (written) written = file.commit(error);
    }
    if (!written) {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }
    session_.tell(written ? "Written: " + path.string() : "The picture could not be written: " + error);
}

bool Window::step(double longestWait) {
    const bool visible = width_ > 0 && height_ > 0;
    if (visible && session_.animated())
        glfwWaitEventsTimeout(std::clamp(lastPicture_ + pictureTime - glfwGetTime(), 1e-4, longestWait));
    else
        glfwWaitEventsTimeout(longestWait);
    if (session_.finished() || glfwWindowShouldClose(handle_)) return false;
    size();
    if (session_.takePictureWish()) writePicture();
    const bool due = session_.animated() && glfwGetTime() >= lastPicture_ + pictureTime * 0.9;
    if (width_ > 0 && height_ > 0 && (session_.hasChanged() || stale_ || due)) draw();
    return true;
}

std::string show(const trig::Settings& settings, const WindowOptions& options) {
    Window window(settings, options);
    std::string error = window.open();
    if (!error.empty()) return error;
    while (window.step(3600)) {
    }
    return "";
}

}  // namespace window
