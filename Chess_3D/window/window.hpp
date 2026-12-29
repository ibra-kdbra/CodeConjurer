// The window of the program: turns events into actions of the session and shows the result.
#pragma once

#include <memory>
#include <optional>
#include <string>

#include "chess3d/play/session.hpp"
#include "chess3d/scene/camera.hpp"
#include "chess3d/scene/layout.hpp"
#include "chess3d/scene/picking.hpp"
#include "renderer.hpp"

namespace window {

struct WindowOptions {
    int width = 1280;
    int height = 720;
    bool sizeGiven = false;   // otherwise the size of the last time is used
    bool levelGiven = false;  // otherwise the level of the last time
    bool fullscreen = false;
    Quality quality = Quality::Normal;
    bool animate = true;
    bool verbose = false;
};

class Window {
public:
    /// `setup.animate` is taken from the options.
    Window(const WindowOptions& options, play::Setup setup, play::Storage storage);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    /// Opens the window. On failure the result is one line for the user.
    std::string open(bool offerRunningGame);
    /// One round: waits for something to happen if nothing moves, then draws if necessary. False after the end.
    bool step();
    /// Runs until the end.
    void run();
    /// Stores settings and the running game.
    void close();

    // The events, also used by the tests.
    void key(int key, int action, int mods);
    void button(int button, int action, int mods);
    void scroll(double amount);
    void drop(const std::string& path);
    /// Moves the pointer to a place in pixels of the picture.
    void movePointer(double x, double y);

    const play::Session& session() const { return *session_; }
    const scene::Camera& camera() const { return camera_; }
    const scene::Layout& layout() const { return layout_; }
    /// The place of a point in space, in pixels of the picture.
    std::optional<std::pair<double, double>> project(scene::Vec3 point) const;
    chess::Square squareUnderPointer();
    GLFWwindow* handle() const { return window_; }
    bool fullscreen() const { return fullscreen_; }
    int framesDrawn() const { return frames_; }
    unsigned glError() const { return glError_; }

private:
    void measure();
    void updatePointer();
    /// Where the pointer was when a button was pressed or released. By now it can be somewhere else.
    void updatePointerForButton();
    void placePointer(double x, double y);
    bool pointerMatters();
    void followTurn();
    void draw();
    void act(const scene::Button& button);
    void toggleFullscreen();
    scene::View view() const { return scene::View(camera_.viewpoint(), layout_.board); }
    double aspect() const { return layout_.board.height > 0 ? layout_.board.width / layout_.board.height : 1; }
    void log(const std::string& text) const;

    WindowOptions options_;
    play::Setup setup_;
    play::Storage storage_;
    play::Settings settings_;
    std::unique_ptr<chess::Thinker> thinker_;
    std::unique_ptr<play::Session> session_;
    GLFWwindow* window_ = nullptr;
    std::unique_ptr<Renderer> renderer_;
    scene::Picker picker_;
    scene::Camera camera_{{0, scene::steepestAngle, 1}};
    scene::Layout layout_;
    play::Pointer pointer_;
    int width_ = 0;  // of the picture in pixels
    int height_ = 0;
    double scale_ = 1;
    bool turning_ = false;  // the view follows the pointer
    int turningButton_ = 0;
    std::optional<std::pair<double, double>> lastEvent_;  // the latest place of the pointer that an event has told, in units of the window
    double pressX_ = 0;
    double pressY_ = 0;
    double lastX_ = 0;
    double lastY_ = 0;
    bool showMoves_ = true;
    bool fullscreen_ = false;
    int savedX_ = 0, savedY_ = 0, savedWidth_ = 0, savedHeight_ = 0;
    bool dirty_ = true;
    bool pointerMoved_ = false;
    int hovered_ = -1;  // what was under the pointer when the picture was drawn
    int shownTenths_ = -1;
    double lastFrame_ = 0;
    int frames_ = 0;
    unsigned glError_ = 0;
};

/// Draws one picture of the position into a file. The result is empty or one line for the user.
std::string saveScreenshot(const WindowOptions& options, const play::Setup& setup, const std::string& file, bool png);

}  // namespace window
