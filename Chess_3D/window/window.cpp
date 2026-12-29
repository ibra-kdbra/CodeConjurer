#include "window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "chess3d/base/files.hpp"
#include "chess3d/base/image.hpp"
#include "chess3d/play/picture.hpp"

namespace window {

using play::Action;
using play::Dialog;
using scene::ButtonId;

namespace {

/// The last message of the window library. It reports errors through a function without context.
std::string& lastError() {
    static std::string text;
    return text;
}

void rememberError(int, const char* text) { lastError() = text ? text : ""; }

std::string firstLine(const std::string& text) { return text.substr(0, text.find('\n')); }

Window& self(GLFWwindow* window) { return *static_cast<Window*>(glfwGetWindowUserPointer(window)); }

/// Starts the window library once for the life of the object.
class Library {
public:
    Library() {
        glfwSetErrorCallback(rememberError);
        started_ = glfwInit() == GLFW_TRUE;
    }
    ~Library() {
        if (started_) glfwTerminate();
    }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    std::string problem() const { return started_ ? "" : "there is no display: " + firstLine(lastError()) + " (--headless commands work without one)"; }

private:
    bool started_;
};

void setContextHints() {
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_STENCIL_BITS, 8);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
}

/// The monitor that shows the largest part of the window.
GLFWmonitor* monitorOf(GLFWwindow* window) {
    int x = 0, y = 0, width = 0, height = 0;
    glfwGetWindowPos(window, &x, &y);
    glfwGetWindowSize(window, &width, &height);
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    GLFWmonitor* best = glfwGetPrimaryMonitor();
    long bestArea = 0;
    for (int i = 0; i < count; ++i) {
        int mx = 0, my = 0;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
        if (!mode) continue;
        const long w = std::min(x + width, mx + mode->width) - std::max(x, mx);
        const long h = std::min(y + height, my + mode->height) - std::max(y, my);
        if (w > 0 && h > 0 && w * h > bestArea) {
            bestArea = w * h;
            best = monitors[i];
        }
    }
    return best;
}

}  // namespace

Window::Window(const WindowOptions& options, play::Setup setup, play::Storage storage)
    : options_(options), setup_(std::move(setup)), storage_(std::move(storage)), picker_(detailOf(options.quality)) {
    setup_.animate = options.animate;
}

Window::~Window() {
    // The session asks the thinker, and both the thinker and the renderer need the library.
    session_.reset();
    thinker_.reset();
    renderer_.reset();
    if (window_) glfwDestroyWindow(window_);
}

void Window::log(const std::string& text) const {
    if (options_.verbose) std::fprintf(stderr, "chess-3d: %s\n", text.c_str());
}

std::string Window::open(bool offerRunningGame) {
    static Library library;
    if (const std::string problem = library.problem(); !problem.empty()) return problem;

    std::string notice;
    settings_ = storage_.loadSettings(notice);
    if (!options_.sizeGiven) {
        options_.width = settings_.width;
        options_.height = settings_.height;
    }
    showMoves_ = settings_.showMoves;
    if (!options_.levelGiven) setup_.level = settings_.level;
    // The window has to fit on the screen it opens on.
    if (GLFWmonitor* monitor = glfwGetPrimaryMonitor()) {
        int x = 0, y = 0, width = 0, height = 0;
        glfwGetMonitorWorkarea(monitor, &x, &y, &width, &height);
        if (!options_.sizeGiven && width > 0 && height > 0) {
            options_.width = std::clamp(options_.width, 320, std::max(320, width));
            options_.height = std::clamp(options_.height, 240, std::max(240, height));
        }
    }

    setContextHints();
    glfwWindowHint(GLFW_SAMPLES, options_.quality == Quality::Low ? 0 : options_.quality == Quality::Normal ? 4 : 8);
    window_ = glfwCreateWindow(options_.width, options_.height, "chess-3d", nullptr, nullptr);
    if (!window_) return "OpenGL 3.3 is not available: " + firstLine(lastError());
    glfwSetWindowSizeLimits(window_, 320, 240, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);

    renderer_ = std::make_unique<Renderer>(options_.quality);
    std::string error, details;
    if (!renderer_->prepare(error, details)) {
        if (!details.empty()) log(details);
        return error;
    }

    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, [](GLFWwindow* w, int key, int, int action, int mods) { self(w).key(key, action, mods); });
    glfwSetMouseButtonCallback(window_, [](GLFWwindow* w, int button, int action, int mods) { self(w).button(button, action, mods); });
    glfwSetScrollCallback(window_, [](GLFWwindow* w, double, double y) { self(w).scroll(y); });
    glfwSetCursorPosCallback(window_, [](GLFWwindow* w, double x, double y) {
        self(w).pointerMoved_ = true;
        self(w).lastEvent_ = std::pair{x, y};
    });
    // When the window moves below a pointer that rests, nothing tells the new place of the pointer in it.
    glfwSetWindowPosCallback(window_, [](GLFWwindow* w, int, int) { self(w).lastEvent_.reset(); });
    glfwSetCursorEnterCallback(window_, [](GLFWwindow* w, int) { self(w).dirty_ = true; });
    glfwSetFramebufferSizeCallback(window_, [](GLFWwindow* w, int, int) { self(w).dirty_ = true; });
    glfwSetWindowRefreshCallback(window_, [](GLFWwindow* w) { self(w).dirty_ = true; });
    glfwSetWindowFocusCallback(window_, [](GLFWwindow* w, int focused) {
        // A button that is released outside does not arrive any more.
        if (!focused) self(w).turning_ = false;
    });
    glfwSetDropCallback(window_, [](GLFWwindow* w, int count, const char** paths) {
        if (count > 0) self(w).drop(paths[0]);
    });

    thinker_ = std::make_unique<chess::Thinker>([] { glfwPostEmptyEvent(); });
    session_ = std::make_unique<play::Session>(setup_, *thinker_, storage_);
    if (!notice.empty()) session_->tell(notice);
    if (offerRunningGame) session_->offerRunningGame();
    if (options_.fullscreen) toggleFullscreen();
    measure();
    if (!session_->takeViewChange()) camera_.lookFrom(chess::Color::White, glfwGetTime(), options_.animate);
    else camera_.lookFrom(session_->person().value_or(session_->game().start().turn()), glfwGetTime(), options_.animate);
    log("window " + std::to_string(width_) + "x" + std::to_string(height_) + " pixels");
    return "";
}

void Window::measure() {
    int width = 0, height = 0;
    glfwGetFramebufferSize(window_, &width, &height);
    float sx = 1, sy = 1;
    glfwGetWindowContentScale(window_, &sx, &sy);
    int windowWidth = 0, windowHeight = 0;
    glfwGetWindowSize(window_, &windowWidth, &windowHeight);
    width_ = width;
    height_ = height;
    scale_ = sx > 0 ? sx : 1;
    layout_ = scene::layoutWindow(width, height, scale_, showMoves_);
    camera_.limitZoom(aspect());
}

/// Asks the system where the pointer is now, so that nothing depends on the last event.
void Window::updatePointer() {
    double x = 0, y = 0;
    glfwGetCursorPos(window_, &x, &y);
    placePointer(x, y);
}

void Window::updatePointerForButton() {
    if (lastEvent_)
        placePointer(lastEvent_->first, lastEvent_->second);
    else
        updatePointer();
}

void Window::placePointer(double x, double y) {
    int windowWidth = 0, windowHeight = 0;
    glfwGetWindowSize(window_, &windowWidth, &windowHeight);
    if (windowWidth <= 0 || windowHeight <= 0) return;
    pointer_.x = x * width_ / windowWidth;
    pointer_.y = y * height_ / windowHeight;
    const scene::View now = view();
    pointer_.square = chess::noSquare;
    pointer_.surface.reset();
    const bool inside = pointer_.x >= 0 && pointer_.y >= 0 && pointer_.x < width_ && pointer_.y < height_;
    if (!inside || session_->dialog() != Dialog::None) return;
    pointer_.square = picker_.squareAt(now, pointer_.x, pointer_.y, session_->game().position());
    if (session_->dragging()) {
        // A piece is taller than its square is deep, so behind its head lies another square. As long as the pointer is still on the piece
        // where it was pressed, this is a click and not a move to that other square.
        if (pointer_.square != session_->selected() && std::hypot(pointer_.x - pressX_, pointer_.y - pressY_) > 3 * scale_) pointer_.draggedFar = true;
        if (pointer_.draggedFar)
            pointer_.square = picker_.squareAt(now, pointer_.x, pointer_.y, session_->game().position(), session_->selected());
        if (const auto ray = now.rayThrough(pointer_.x, pointer_.y); ray && ray->direction.y < -1e-6)
            pointer_.surface = ray->origin + ray->direction * (-ray->origin.y / ray->direction.y);
        // What counts for a dragged piece is the square below the pointer, not a piece that hides it.
        const chess::Square surface = scene::Picker::surfaceAt(now, pointer_.x, pointer_.y);
        if (pointer_.draggedFar && surface != chess::noSquare) pointer_.square = surface;
    }
}

chess::Square Window::squareUnderPointer() {
    measure();
    updatePointer();
    return pointer_.square;
}

void Window::movePointer(double x, double y) {
    int windowWidth = 0, windowHeight = 0;
    glfwGetWindowSize(window_, &windowWidth, &windowHeight);
    if (width_ > 0 && height_ > 0) glfwSetCursorPos(window_, x * windowWidth / width_, y * windowHeight / height_);
    // GLFW does not report the new place as an event, but it can still report the one before. Asking for the place waits for the system.
    glfwGetCursorPos(window_, &x, &y);
    glfwPollEvents();
    lastEvent_.reset();
    dirty_ = true;
}

std::optional<std::pair<double, double>> Window::project(scene::Vec3 point) const { return view().project(point); }

/// Turns the view by the way of the pointer since the last time.
void Window::followTurn() {
    // Half a turn for the whole width of the picture.
    const double reach = std::max(1.0, std::min(layout_.board.width, layout_.board.height));
    if (turning_ && (pointer_.x != lastX_ || pointer_.y != lastY_))
        camera_.turnBy(-(pointer_.x - lastX_) / reach * scene::pi, (pointer_.y - lastY_) / reach * scene::pi * 0.75);
    lastX_ = pointer_.x;
    lastY_ = pointer_.y;
}

void Window::button(int button, int action, int mods) {
    dirty_ = true;
    if (width_ <= 0 || height_ <= 0) return;
    const bool left = button == GLFW_MOUSE_BUTTON_LEFT;
    if (left && action == GLFW_PRESS) pointer_.draggedFar = false;
    updatePointerForButton();
    followTurn();
    if (action == GLFW_RELEASE) {
        if (left) {
            session_->release(pointer_.square);
            pointer_.draggedFar = false;
        }
        if (button == turningButton_) turning_ = false;
        return;
    }
    if (left) {
        pressX_ = pointer_.x;
        pressY_ = pointer_.y;
    }
    const bool turns = button == GLFW_MOUSE_BUTTON_MIDDLE || button == GLFW_MOUSE_BUTTON_RIGHT || (left && (mods & GLFW_MOD_SHIFT));
    if (const auto box = boxFor(*session_, layout_, width_, height_)) {
        if (left)
            if (const auto* pressed = scene::buttonAt(box->buttons, pointer_.x, pointer_.y)) act(scene::Button(*pressed));
        return;
    }
    if (turns) {
        if (!turning_ && layout_.board.contains(pointer_.x, pointer_.y)) {
            turning_ = true;
            turningButton_ = button;
        }
        return;
    }
    if (!left) return;
    if (const auto* pressed = scene::buttonAt(layout_.buttons, pointer_.x, pointer_.y)) {
        act(scene::Button(*pressed));
        return;
    }
    session_->press(pointer_.square);
}

void Window::scroll(double amount) {
    dirty_ = true;
    if (session_->dialog() == Dialog::Files) {
        session_->moveInList(amount > 0 ? -1 : 1);
        return;
    }
    if (session_->dialog() == Dialog::None && std::isfinite(amount)) camera_.zoomBy(std::pow(0.9, std::clamp(amount, -20.0, 20.0)), aspect());
}

void Window::drop(const std::string& path) {
    dirty_ = true;
    session_->openFile(base::fs::u8path(path));
}

void Window::act(const scene::Button& button) {
    const double now = glfwGetTime();
    switch (button.id) {
        case ButtonId::Help: session_->perform(Action::Help); break;
        case ButtonId::NewGame: session_->perform(Action::NewGame); break;
        case ButtonId::Undo: session_->perform(Action::Undo); break;
        case ButtonId::Redo: session_->perform(Action::Redo); break;
        case ButtonId::Save: session_->perform(Action::Save); break;
        case ButtonId::Open: session_->perform(Action::Open); break;
        case ButtonId::Draw: session_->perform(Action::Draw); break;
        case ButtonId::Resign: session_->perform(Action::Resign); break;
        case ButtonId::Quit: session_->perform(Action::Quit); break;
        case ButtonId::LevelDown: session_->perform(Action::LevelDown); break;
        case ButtonId::LevelUp: session_->perform(Action::LevelUp); break;
        case ButtonId::Flip: camera_.lookFromOtherSide(now, options_.animate); break;
        case ButtonId::StandardView: camera_.lookFrom(session_->person().value_or(chess::Color::White), now, options_.animate); break;
        case ButtonId::MoveList:
            showMoves_ = !showMoves_;
            measure();
            break;
        case ButtonId::Yes: session_->answer(true); break;
        case ButtonId::No: session_->answer(false); break;
        case ButtonId::Close: session_->perform(Action::Cancel); break;
        case ButtonId::Queen: session_->choosePromotion(chess::Kind::Queen); break;
        case ButtonId::Rook: session_->choosePromotion(chess::Kind::Rook); break;
        case ButtonId::Bishop: session_->choosePromotion(chess::Kind::Bishop); break;
        case ButtonId::Knight: session_->choosePromotion(chess::Kind::Knight); break;
        case ButtonId::FileRow: session_->chooseFile(static_cast<std::size_t>(button.row)); break;
    }
}

void Window::key(int key, int action, int mods) {
    if (action == GLFW_RELEASE) return;
    dirty_ = true;
    const bool first = action == GLFW_PRESS;  // the others are repeated while the key is held
    const Dialog dialog = session_->dialog();
    const auto press = [this](ButtonId id) { act({id, {}, "", "", 0}); };

    // Letters and signs follow the layout of the keyboard, not the place of the key.
    char letter = 0;
    if (const char* name = glfwGetKeyName(key, 0); name && name[0] && !name[1]) letter = name[0];
    if (letter >= 'a' && letter <= 'z') letter = static_cast<char>(letter - 'a' + 'A');
    if (!letter && key >= GLFW_KEY_A && key <= GLFW_KEY_Z) letter = static_cast<char>('A' + key - GLFW_KEY_A);

    // Keys that move something repeat, also inside the list of files.
    if (dialog == Dialog::Files) {
        if (key == GLFW_KEY_UP) session_->moveInList(-1);
        if (key == GLFW_KEY_DOWN) session_->moveInList(1);
        if (key == GLFW_KEY_PAGE_UP) session_->moveInList(-10);
        if (key == GLFW_KEY_PAGE_DOWN) session_->moveInList(10);
    } else if (dialog == Dialog::None) {
        int right = 0, forward = 0;
        if (key == GLFW_KEY_RIGHT) right = 1;
        if (key == GLFW_KEY_LEFT) right = -1;
        if (key == GLFW_KEY_UP) forward = 1;
        if (key == GLFW_KEY_DOWN) forward = -1;
        if (right || forward) {
            // "Up" leads away from the player, whatever side the board is seen from.
            const double turn = camera_.viewpoint().turn;
            const int c = static_cast<int>(std::lround(std::cos(turn)));
            const int s = c == 0 ? (std::sin(turn) > 0 ? 1 : -1) : 0;
            session_->moveMarker(right * c - forward * s, forward * c + right * s);
        }
        if (letter == '+' || letter == '=' || key == GLFW_KEY_KP_ADD || (!letter && key == GLFW_KEY_EQUAL)) scroll(1);
        if (letter == '-' || key == GLFW_KEY_KP_SUBTRACT || (!letter && key == GLFW_KEY_MINUS)) scroll(-1);
    }
    if (!first || (mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER))) return;

    if (key == GLFW_KEY_ESCAPE) {
        session_->perform(Action::Cancel);
        return;
    }
    if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
        session_->perform(Action::Confirm);
        return;
    }
    if (dialog == Dialog::Promotion) {
        if (letter == 'Q' || key == GLFW_KEY_1 || key == GLFW_KEY_KP_1) press(ButtonId::Queen);
        if (letter == 'R' || key == GLFW_KEY_2 || key == GLFW_KEY_KP_2) press(ButtonId::Rook);
        if (letter == 'B' || key == GLFW_KEY_3 || key == GLFW_KEY_KP_3) press(ButtonId::Bishop);
        if (letter == 'N' || key == GLFW_KEY_4 || key == GLFW_KEY_KP_4) press(ButtonId::Knight);
        return;
    }
    if (dialog != Dialog::None && dialog != Dialog::Help) {
        if (letter == 'Y') session_->answer(true);
        if (letter == 'N') session_->answer(false);
        return;
    }
    if (key == GLFW_KEY_F1 || letter == 'H') press(ButtonId::Help);
    if (dialog != Dialog::None) return;
    if (letter == 'F' || key == GLFW_KEY_F11) toggleFullscreen();
    if (letter == '[' || (!letter && key == GLFW_KEY_LEFT_BRACKET)) press(ButtonId::LevelDown);
    if (letter == ']' || (!letter && key == GLFW_KEY_RIGHT_BRACKET)) press(ButtonId::LevelUp);
    switch (letter) {
        case 'U': press((mods & GLFW_MOD_SHIFT) ? ButtonId::Redo : ButtonId::Undo); break;
        case 'R': press(ButtonId::NewGame); break;
        case 'C': press(ButtonId::StandardView); break;
        case 'V': press(ButtonId::Flip); break;
        case 'S': press(ButtonId::Save); break;
        case 'O': press(ButtonId::Open); break;
        case 'D': press(ButtonId::Draw); break;
        case 'G': press(ButtonId::Resign); break;
        case 'L': press(ButtonId::MoveList); break;
        default: break;
    }
}

void Window::toggleFullscreen() {
    if (fullscreen_) {
        glfwSetWindowMonitor(window_, nullptr, savedX_, savedY_, savedWidth_, savedHeight_, GLFW_DONT_CARE);
        fullscreen_ = false;
    } else {
        GLFWmonitor* monitor = monitorOf(window_);
        const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
        if (!mode) {
            session_->tell("This system has no full screen.");
            return;
        }
        glfwGetWindowPos(window_, &savedX_, &savedY_);
        glfwGetWindowSize(window_, &savedWidth_, &savedHeight_);
        // Exactly the present mode, so that neither resolution nor refresh rate change.
        glfwSetWindowMonitor(window_, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        fullscreen_ = true;
    }
    dirty_ = true;
}

/// True if the picture depends on the new place of the pointer: something is dragged, or it is over another square or button.
bool Window::pointerMatters() {
    measure();
    updatePointer();
    if (turning_ || session_->dragging()) return true;
    int hovered = -1;
    const auto find = [&](const std::vector<scene::Button>& buttons) {
        for (std::size_t i = 0; i < buttons.size(); ++i)
            if (buttons[i].area.contains(pointer_.x, pointer_.y)) hovered = 100 + static_cast<int>(i);
    };
    if (const auto box = boxFor(*session_, layout_, width_, height_))
        find(box->buttons);
    else if (session_->targets() && pointer_.square != chess::noSquare)
        hovered = pointer_.square;
    else
        find(layout_.buttons);
    const bool changed = hovered != hovered_;
    hovered_ = hovered;
    return changed;
}

void Window::draw() {
    const scene::View now = view();
    const play::Picture picture = compose(*session_, layout_, now, width_, height_, pointer_, options_.quality == Quality::Low);
    renderer_->draw(picture, now, width_, height_);
    if (const unsigned code = renderer_->takeGlError()) {
        if (!glError_) log("OpenGL error " + std::to_string(code));
        glError_ = code;
    }
    glfwSwapBuffers(window_);
    ++frames_;
}

bool Window::step() {
    int width = 0, height = 0;
    glfwGetFramebufferSize(window_, &width, &height);
    const bool visible = width > 0 && height > 0 && !glfwGetWindowAttrib(window_, GLFW_ICONIFIED);
    const bool moving = visible && (session_->animating() || camera_.moving());
    if (moving) {
        // The screen sets the pace; where it does not, 60 pictures per second are enough.
        const double rest = lastFrame_ + 1.0 / 62 - glfwGetTime();
        if (rest > 0.001)
            glfwWaitEventsTimeout(rest);
        else
            glfwPollEvents();
    } else if (dirty_ && visible) {
        glfwPollEvents();
    } else if (session_->thinking()) {
        glfwWaitEventsTimeout(visible ? 0.05 : 0.5);
    } else {
        glfwWaitEvents();
    }

    const double time = glfwGetTime();
    const auto plies = session_->game().plyCount();
    const bool wasMoving = session_->animating() || camera_.moving();
    session_->advance(time);
    if (session_->game().plyCount() != plies || wasMoving) dirty_ = true;
    if (const auto side = session_->takeViewChange()) camera_.lookFrom(*side, time, options_.animate);
    camera_.advance(time);
    if (glfwWindowShouldClose(window_) || session_->wantsToEnd()) return false;

    glfwGetFramebufferSize(window_, &width, &height);
    if (width <= 0 || height <= 0 || glfwGetWindowAttrib(window_, GLFW_ICONIFIED)) return true;
    if (width != width_ || height != height_) dirty_ = true;
    const int tenths = session_->thinking() ? static_cast<int>(session_->thinkingSeconds() * 5) : -1;
    if (tenths != shownTenths_) dirty_ = true;
    if (pointerMoved_ && pointerMatters()) dirty_ = true;
    pointerMoved_ = false;
    if (!dirty_ && !session_->animating() && !camera_.moving()) return true;

    measure();
    updatePointer();
    followTurn();
    dirty_ = false;
    shownTenths_ = tenths;
    lastFrame_ = time;
    draw();
    return true;
}

void Window::run() {
    while (step()) {}
}

void Window::close() {
    if (!window_ || !session_) return;
    settings_.level = session_->level();
    settings_.showMoves = showMoves_;
    if (!options_.sizeGiven) {
        int width = savedWidth_, height = savedHeight_;
        if (!fullscreen_) glfwGetWindowSize(window_, &width, &height);
        settings_.width = std::clamp(width, 320, 16384);
        settings_.height = std::clamp(height, 240, 16384);
    }
    std::string notice;
    storage_.saveSettings(settings_, notice);
    if (!notice.empty()) log(notice);
    glfwHideWindow(window_);
}

std::string saveScreenshot(const WindowOptions& options, const play::Setup& setup, const std::string& file, bool png) {
    const Library library;
    if (const std::string problem = library.problem(); !problem.empty()) return problem;
    setContextHints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* handle = glfwCreateWindow(64, 64, "chess-3d", nullptr, nullptr);
    if (!handle) return "OpenGL 3.3 is not available: " + firstLine(lastError());
    glfwMakeContextCurrent(handle);

    struct Nobody : chess::Player {
        void ask(std::vector<chess::Position>, chess::Limits) override {}
        void withdraw() override {}
        std::optional<chess::Report> answer() override { return std::nullopt; }
    } nobody;
    play::Storage nowhere({}, {}, {});
    std::string error;
    {
        Renderer renderer(options.quality);
        std::string details;
        if (!renderer.prepare(error, details)) {
            if (options.verbose && !details.empty()) std::fprintf(stderr, "chess-3d: %s\n", details.c_str());
        } else {
            play::Session session(setup, nobody, nowhere);
            session.tell("");
            const scene::Layout layout = scene::layoutWindow(options.width, options.height, 1, true);
            const bool black = session.takeViewChange() == chess::Color::Black;
            const scene::View view({black ? scene::pi : 0, scene::standardAngle, 1}, layout.board);
            const play::Picture picture = compose(session, layout, view, options.width, options.height, {}, options.quality == Quality::Low);
            base::OutputFile output(base::fs::u8path(file));
            base::ImageWriter writer(output, png ? base::ImageFormat::Png : base::ImageFormat::Ppm, options.width, options.height);
            const bool drawn = renderer.drawToMemory(picture, view, options.width, options.height,
                                                     [&](const std::uint8_t* rows, int count) { writer.rows(rows, count); }, error);
            if (drawn) {
                writer.finish();
                std::string reason;
                if (!output.commit(reason)) error = file + " cannot be written: " + reason;
            }
        }
    }
    glfwDestroyWindow(handle);
    return error;
}

}  // namespace window
