#include <SDL.h>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "arguments.hpp"
#include "keyboard.hpp"
#include "output.hpp"
#include "session.hpp"
#include "version.hpp"

namespace {

using namespace kfs;
using namespace kfs::apps;
using namespace kfs::viewer;

struct ViewerOptions {
    RunArguments run;
    std::uint64_t frames = 0;  // 0: until the user closes the window
    std::optional<std::string> screenshot;
};

[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what + ": " + SDL_GetError()); }

struct SdlSession {
    SdlSession() {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) fail("cannot open a display");
    }
    ~SdlSession() { SDL_Quit(); }
    SdlSession(const SdlSession&) = delete;
    SdlSession& operator=(const SdlSession&) = delete;
};

struct Destroy {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
    void operator()(SDL_Renderer* renderer) const { SDL_DestroyRenderer(renderer); }
    void operator()(SDL_Surface* surface) const { SDL_FreeSurface(surface); }
};
template <class Thing>
using Owned = std::unique_ptr<Thing, Destroy>;

/// SDL has drivers that draw into nothing. Unless somebody has asked for one, running that way would mean an invisible
/// program that never ends.
void refuse_invisible_display() {
    const char* wanted = std::getenv("SDL_VIDEODRIVER");
    const char* driver = SDL_GetCurrentVideoDriver();
    const std::string_view name = driver != nullptr ? driver : "";
    const bool invisible = name == "dummy" || name == "offscreen" || name == "evdev";
    if (invisible && (wanted == nullptr || *wanted == '\0')) throw std::runtime_error("there is no display");
}

class Window {
public:
    Window() {
        refuse_invisible_display();
        window_.reset(SDL_CreateWindow("kfview", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 800,
                                       SDL_WINDOW_RESIZABLE));
        if (!window_) fail("cannot open a window");
        renderer_.reset(SDL_CreateRenderer(window_.get(), -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC));
        if (!renderer_) renderer_.reset(SDL_CreateRenderer(window_.get(), -1, SDL_RENDERER_SOFTWARE));
        if (!renderer_) fail("cannot draw into the window");
        SDL_SetRenderDrawBlendMode(renderer_.get(), SDL_BLENDMODE_BLEND);
        SDL_SetWindowMinimumSize(window_.get(), 480, 360);
    }

    void draw(const Session& session) {
        int width = 0;
        int height = 0;
        if (SDL_GetRendererOutputSize(renderer_.get(), &width, &height) != 0) fail("cannot draw into the window");
        Painting painting;
        session.paint(painting, width, height);
        vertices_.clear();
        for (const Corner& c : painting.corners()) {
            vertices_.push_back({{c.x, c.y}, {c.colour.r, c.colour.g, c.colour.b, c.colour.a}, {0, 0}});
        }
        SDL_SetRenderDrawColor(renderer_.get(), 0, 0, 0, 255);
        SDL_RenderClear(renderer_.get());
        if (SDL_RenderGeometry(renderer_.get(), nullptr, vertices_.data(), static_cast<int>(vertices_.size()), nullptr,
                               0) != 0) {
            fail("cannot draw into the window");
        }
        if (const std::string title = session.title(); title != title_) {
            title_ = title;
            SDL_SetWindowTitle(window_.get(), title.c_str());
        }
    }

    /// Reads the picture back before it is shown, because its content is undefined afterwards.
    void save(const std::string& file) {
        int width = 0;
        int height = 0;
        SDL_GetRendererOutputSize(renderer_.get(), &width, &height);
        const Owned<SDL_Surface> surface(SDL_CreateRGBSurfaceWithFormat(0, width, height, 24, SDL_PIXELFORMAT_RGB24));
        if (!surface ||
            SDL_RenderReadPixels(renderer_.get(), nullptr, SDL_PIXELFORMAT_RGB24, surface->pixels, surface->pitch) != 0 ||
            SDL_SaveBMP(surface.get(), file.c_str()) != 0) {
            fail("cannot write the picture '" + file + "'");
        }
    }

    void show() { SDL_RenderPresent(renderer_.get()); }

private:
    Owned<SDL_Window> window_;
    Owned<SDL_Renderer> renderer_;
    std::vector<SDL_Vertex> vertices_;
    std::string title_;
};

/// Returns false if the user wants to quit. `held` says whether the last key repeats itself; the text that it types
/// arrives as an event of its own.
bool handle_events(Session& session, bool& held) {
    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
        if (event.type == SDL_QUIT) return false;
        if (event.type == SDL_KEYDOWN) {
            const SDL_Keysym key = event.key.keysym;
            held = event.key.repeat != 0;
            if (key.sym == SDLK_ESCAPE) return false;
            const bool plain = (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE)) == 0;
            if (plain && key.sym >= SDLK_SPACE && key.sym <= SDLK_z) pressed(static_cast<char>(key.sym), held, session);
        }
        if (event.type == SDL_TEXTINPUT) typed(event.text.text, held, session);
        if (event.type == SDL_MOUSEWHEEL) {
            session.zoom(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y);
        }
    }
    return true;
}

void print_help() {
    std::cout << "Usage: kfview [options]\n"
                 "Shows a simulated vehicle, its measurements and the estimate of a Kalman filter in a window.\n\n"
              << RunArguments::help()
              << "  --frames N               show N pictures, one simulation step each, then stop\n"
                 "  --screenshot FILE        with --frames: save the last picture as BMP\n"
                 "  --help, --version\n\n"
                 "Keys:\n"
              << key_help()
              << "\n\nAt the end the report of 'kfsim run' is printed.\n"
                 "Exit status: 0 success, 1 failure, 2 wrong usage or bad scenario.\n";
}

int show(Session& session, const ViewerOptions& options) {
    const SdlSession sdl;
    Window window;
    SDL_StartTextInput();
    bool held = false;
    std::uint64_t last_time = SDL_GetPerformanceCounter();
    for (std::uint64_t frame = 1; handle_events(session, held); ++frame) {
        const std::uint64_t now = SDL_GetPerformanceCounter();
        if (options.frames > 0) {
            session.step();
        } else {
            session.tick(static_cast<double>(now - last_time) / static_cast<double>(SDL_GetPerformanceFrequency()));
        }
        last_time = now;
        window.draw(session);
        const bool last = frame == options.frames;
        if (last && options.screenshot) window.save(*options.screenshot);
        window.show();
        if (last) break;
        // Not every renderer waits for the screen. Without this the program would keep a processor core busy.
        const double spent =
            static_cast<double>(SDL_GetPerformanceCounter() - now) / static_cast<double>(SDL_GetPerformanceFrequency());
        if (options.frames == 0 && spent < 0.008) SDL_Delay(static_cast<Uint32>(1000 * (0.008 - spent)) + 1);
    }
    return exit_ok;
}

int run(std::vector<std::string> words) {
    ViewerOptions options;
    Arguments arguments(std::move(words));
    while (const std::optional<std::string> option = arguments.next()) {
        if (options.run.take(*option, arguments)) continue;
        if (*option == "--frames") {
            options.frames = parse_integer(*option, arguments.value(), 1, 1'000'000'000);
        } else if (*option == "--screenshot") {
            options.screenshot = arguments.value();
        } else if (*option == "--help") {
            print_help();
            return exit_ok;
        } else if (*option == "--version") {
            std::cout << "kfview " << version << '\n';
            return exit_ok;
        } else {
            throw UsageError("unknown option " + in_quotes(*option));
        }
    }
    if (options.screenshot && options.frames == 0) throw UsageError("--screenshot needs --frames");
    if (options.screenshot) options.run.check_output("--screenshot", *options.screenshot);

    Session session(options.run.scenario(), options.run.options());
    const int status = show(session, options);
    for (const std::string& warning : session.simulation().warnings()) std::cerr << "kfview: warning: " << warning << '\n';
    write_report(std::cout, session.simulation());
    if (!std::cout.flush()) throw std::runtime_error("cannot write the report");
    if (session.failure()) throw FilterError(*session.failure());
    return status;
}

}  // namespace

int main(int argc, char** argv) { return run_program("kfview", run, argc, argv); }
