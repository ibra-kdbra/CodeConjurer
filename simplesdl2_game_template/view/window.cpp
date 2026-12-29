#include "window.hpp"

#include <SDL.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>

#include "painter.hpp"
#include "step_clock.hpp"

namespace muster {
namespace {

constexpr int idleWait = 200;          // milliseconds; after this time signals are looked at
constexpr double shortestPicture = 1.0 / 125;  // seconds, for screens that do not wait for the next picture

struct Close {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
    void operator()(SDL_Renderer* renderer) const { SDL_DestroyRenderer(renderer); }
};

[[noreturn]] void failWith(const char* what) { throw std::runtime_error(std::string(what) + ": " + SDL_GetError()); }

double seconds() { return static_cast<double>(SDL_GetPerformanceCounter()) / static_cast<double>(SDL_GetPerformanceFrequency()); }

std::optional<Button> buttonOf(Uint8 button) {
    switch (button) {
        case SDL_BUTTON_LEFT: return Button::Left;
        case SDL_BUTTON_MIDDLE: return Button::Middle;
        case SDL_BUTTON_RIGHT: return Button::Right;
        default: return std::nullopt;
    }
}

Key keyFrom(SDL_Keycode code) {
    if (code >= 'a' && code <= 'z') return keyOf(static_cast<char>(code - 'a' + 'A'));
    if (code >= '0' && code <= '9') return keyOf(static_cast<char>(code));
    switch (code) {
        case SDLK_ESCAPE: return Key::Escape;
        case SDLK_DELETE: return Key::Delete;
        case SDLK_F1: return Key::Help;
        case SDLK_LEFT: return Key::Left;
        case SDLK_RIGHT: return Key::Right;
        case SDLK_UP: return Key::Up;
        case SDLK_DOWN: return Key::Down;
        case SDLK_LSHIFT:
        case SDLK_RSHIFT: return Key::Shift;
        case SDLK_LCTRL:
        case SDLK_RCTRL: return Key::Ctrl;
        case SDLK_LALT: return Key::Alt;
        default: return Key::Other;
    }
}

// On some keyboards the digits need Shift; the place of the key counts then.
Key keyFrom(const SDL_Keysym& key) {
    const Key byLetter = keyFrom(key.sym);
    // Keyboards with other letters, Cyrillic or Greek for instance: the key in the place of the Latin letter counts.
    if (key.sym >= 0x80 && !(key.sym & SDLK_SCANCODE_MASK) && key.scancode >= SDL_SCANCODE_A && key.scancode <= SDL_SCANCODE_Z)
        return keyOf(static_cast<char>('A' + (key.scancode - SDL_SCANCODE_A)));
    if (byLetter != Key::Other || key.scancode < SDL_SCANCODE_1 || key.scancode > SDL_SCANCODE_9) return byLetter;
    return keyOf(static_cast<char>('1' + (key.scancode - SDL_SCANCODE_1)));
}

class Loop {
public:
    Loop(Commander& commander, const Looks& looks, const WindowSettings& settings, const Script* script)
        : commander_(commander), looks_(looks) {
        window_.reset(SDL_CreateWindow(settings.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, settings.width, settings.height,
                                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
        if (!window_) failWith("no window is possible");
        for (const Uint32 flags : {Uint32{SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC}, Uint32{0}, Uint32{SDL_RENDERER_SOFTWARE}}) {
            renderer_.reset(SDL_CreateRenderer(window_.get(), -1, flags));
            if (renderer_) break;
        }
        if (!renderer_) failWith("nothing can be drawn in the window");
        if (script) {
            run_.emplace(*script, commander, ScriptRun::Surroundings{std::cout, std::cerr, [&](const std::string& file, double now) {
                                                                         writePicture(file, commander, looks, now);
                                                                     }});
            scriptRuns_ = true;
        }
        resized();
    }

    int run(const std::atomic<bool>& stop) {
        double before = seconds();
        while (!stop && !ends_ && !commander_.wantsToEnd()) {
            now_ = seconds();
            const bool isBusy = scriptRuns_ || commander_.isBusy(now_);
            SDL_Event event;
            if (!isBusy && !needsPicture_ && SDL_WaitEventTimeout(&event, idleWait)) take(event);
            while (SDL_PollEvent(&event)) take(event);

            now_ = seconds();
            // Time that passed while nothing went on does not count.
            if (isBusy) pass(now_ - before);
            before = now_;
            if (isBusy || wasBusy_ || needsPicture_) draw();
            wasBusy_ = isBusy;
        }
        return run_ && run_->failures() > 0 ? 1 : 0;
    }

private:
    void take(const SDL_Event& event) {
        const auto give = [&](const Input& input) {
            commander_.handle(input, seconds());
            needsPicture_ = true;
        };
        switch (event.type) {
            case SDL_QUIT: ends_ = true; break;
            case SDL_MOUSEMOTION: give(Input::move({static_cast<double>(event.motion.x), static_cast<double>(event.motion.y)})); break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP: {
                const auto button = buttonOf(event.button.button);
                if (!button) break;
                const Point place{static_cast<double>(event.button.x), static_cast<double>(event.button.y)};
                const bool down = event.type == SDL_MOUSEBUTTONDOWN;
                // Movements outside the window are reported as long as a button is held.
                if (down || SDL_GetMouseState(nullptr, nullptr) == 0) SDL_CaptureMouse(down ? SDL_TRUE : SDL_FALSE);
                give(down ? Input::down(*button, place) : Input::up(*button, place));
                break;
            }
            case SDL_MOUSEWHEEL: {
                const double turns = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
                give(Input::wheel(turns, commander_.camera().toWindow(commander_.pointer())));
                break;
            }
            case SDL_KEYDOWN: give(Input::press(keyFrom(event.key.keysym), event.key.repeat != 0)); break;
            case SDL_KEYUP: {
                const Key key = keyFrom(event.key.keysym);
                // There are two keys for Shift and two for Ctrl; the other one may still be held.
                if (key == Key::Shift && (event.key.keysym.mod & KMOD_SHIFT)) break;
                if (key == Key::Ctrl && (event.key.keysym.mod & KMOD_CTRL)) break;
                give(Input::lift(key));
                break;
            }
            case SDL_WINDOWEVENT:
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) give(Input::focusLost());
                if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || event.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED) resized();
                needsPicture_ = true;
                break;
            case SDL_RENDER_TARGETS_RESET:
            case SDL_RENDER_DEVICE_RESET: needsPicture_ = true; break;
            default: break;
        }
    }

    void resized() {
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(window_.get(), &width, &height);
        commander_.handle(Input::resize(width, height), now_);
        needsPicture_ = true;
    }

    void pass(double time) {
        if (commander_.paused() && !scriptRuns_) {
            commander_.pass(time);
            return;
        }
        for (int due = clock_.pass(time); due > 0; --due) {
            if (scriptRuns_) {
                scriptRuns_ = run_->step(now_);
                if (run_->wantsToEnd()) ends_ = true;
            } else {
                commander_.world().step();
                commander_.pass(1.0 / World::stepsPerSecond);
            }
        }
        commander_.setFraction(commander_.world().atRest() ? 1 : clock_.fraction());
    }

    void draw() {
        needsPicture_ = false;
        if (SDL_GetWindowFlags(window_.get()) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(20);
            return;
        }
        int width = 0;
        SDL_GetRendererOutputSize(renderer_.get(), &width, nullptr);
        PictureSettings settings;
        settings.pixelsPerPoint = static_cast<double>(std::max(1, width)) / commander_.camera().width();
        settings.now = now_;
        settings.status = status();
        paint(renderer_.get(), commander_, looks_, settings);
        SDL_RenderPresent(renderer_.get());
        const double rest = shortestPicture - (seconds() - lastPicture_);
        if (rest > 0) SDL_Delay(static_cast<Uint32>(rest * 1000));
        lastPicture_ = seconds();
        ++pictures_;
    }

    std::string status() {
        if (now_ - countedSince_ >= 1) {
            rate_ = static_cast<int>(pictures_ / (now_ - countedSince_) + 0.5);
            countedSince_ = now_;
            pictures_ = 0;
        }
        const std::string units = std::to_string(commander_.world().unitCount()) + " units, " + std::to_string(commander_.selection().size()) + " selected";
        const bool counts = commander_.isBusy(now_) && wasBusy_;
        return units + (counts ? ", " + std::to_string(rate_) + " pictures/s" : "") + "  F1: help";
    }

    Commander& commander_;
    const Looks& looks_;
    std::unique_ptr<SDL_Window, Close> window_;
    std::unique_ptr<SDL_Renderer, Close> renderer_;
    std::optional<ScriptRun> run_;
    bool scriptRuns_ = false;
    StepClock clock_{World::stepsPerSecond};
    double now_ = 0;
    bool ends_ = false;
    bool needsPicture_ = true;
    bool wasBusy_ = false;
    double lastPicture_ = 0;
    double countedSince_ = 0;
    int pictures_ = 0;
    int rate_ = 0;
};

}  // namespace

Screen::Screen() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) failWith("there is no screen");
    // Without a screen SDL can take a driver that shows nothing. That is right only for those who ask for it.
    const char* wanted = SDL_getenv("SDL_VIDEODRIVER");
    const std::string driver = SDL_GetCurrentVideoDriver();
    if ((wanted == nullptr || *wanted == '\0') && (driver == "offscreen" || driver == "dummy")) {
        SDL_Quit();
        throw std::runtime_error("there is no screen: neither DISPLAY nor WAYLAND_DISPLAY leads to one");
    }
}
Screen::~Screen() { SDL_Quit(); }

WindowSettings fitToScreen(WindowSettings settings) {
    SDL_Rect screen;
    if (settings.shrinkToScreen && SDL_GetDisplayUsableBounds(0, &screen) == 0) {
        settings.width = std::clamp(screen.w - 20, 200, settings.width);
        settings.height = std::clamp(screen.h - 60, 200, settings.height);
    }
    return settings;
}

int runWindow(Commander& commander, const Looks& looks, const WindowSettings& settings, const Script* script, const std::atomic<bool>& stop) {
    Loop loop(commander, looks, settings, script);
    return loop.run(stop);
}

}  // namespace muster
