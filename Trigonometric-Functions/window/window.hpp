// The window. It shows the picture that the library paints in memory, and hands keys and mouse on to the session.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "trig/picture.hpp"
#include "trig/raster.hpp"
#include "trig/session.hpp"

struct GLFWwindow;

namespace window {

struct WindowOptions {
    std::optional<int> width;
    std::optional<int> height;
    double time = 0;
};

class Window {
public:
    Window(const trig::Settings& settings, const WindowOptions& options);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    /// Opens the window. A message if that is not possible.
    std::string open();
    /// Handles what has happened and draws if something has changed. Waits for the next event or picture, at most the given seconds.
    /// False when the window is to be closed.
    bool step(double longestWait);

    trig::Session& session() { return session_; }
    GLFWwindow* handle() const { return handle_; }
    /// The picture that was shown last, and how many there have been.
    const trig::Raster& shown() const { return *shown_; }
    long long pictures() const { return pictures_; }

    /// Puts the last picture into the back buffer, from where the window gets it.
    void sendPicture() const;

private:
    static Window& of(GLFWwindow* handle);
    static void onKey(GLFWwindow* handle, int key, int scancode, int action, int modifiers);
    void size();
    void draw();
    void prepare();
    void writePicture();

    trig::Session session_;
    WindowOptions options_;
    GLFWwindow* handle_ = nullptr;
    bool started_ = false;  // the window library
    bool stale_ = true;     // the window itself needs its picture again
    double lastPicture_ = -1;
    long long pictures_ = 0;

    int width_ = 0;  // in pixels, 0 while the window is minimised
    int height_ = 0;
    double scale_ = 1;
    double pixelsPerUnit_ = 1;  // of the coordinates of the mouse

    // Prepared for the present settings: the parts of the picture that do not move.
    long long version_ = -1;
    std::unique_ptr<trig::Scene> scene_;
    std::unique_ptr<trig::Raster> bright_;
    std::unique_ptr<trig::Raster> faint_;
    std::unique_ptr<trig::Raster> shown_;
};

/// Opens a window and returns when the user ends it. The result is a message if something went wrong.
std::string show(const trig::Settings& settings, const WindowOptions& options);

}  // namespace window
