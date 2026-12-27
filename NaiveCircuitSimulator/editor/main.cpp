// The window of the editor: passes on what the user does and shows what the session draws.

#include <algorithm>
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "../app/files.hpp"
#include "layout.hpp"
#include "nodewise/netlist.hpp"
#include "nodewise/version.hpp"
#include "session.hpp"

namespace {

using nodewise::editor::Button;
using nodewise::editor::Canvas;
using nodewise::editor::Key;
using nodewise::editor::Session;
using nodewise::editor::Spot;

enum ExitCode { success = 0, no_window = 1, wrong_usage = 2, wrong_netlist = 3, file_failure = 4 };

const char* const usage_text =
    "usage: nodewise-editor [options] [FILE]\n"
    "\n"
    "Draws the circuit in FILE and lets it be changed.\n"
    "\n"
    "  --screenshot FILE   draw one picture without opening a window and save it as a BMP file\n"
    "  --size WxH          size of the window or picture, default 1000x700, at least 640x482\n"
    "  --select NAME       begin with this part selected\n"
    "  --help, --version\n";

class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
class WindowError : public std::runtime_error {
public:
    explicit WindowError(const std::string& what) : std::runtime_error(what + ": " + SDL_GetError()) {}
};

struct Options {
    std::string input;
    std::string screenshot;
    std::string selected;
    int width = 1000;
    int height = 700;
    bool help = false;
    bool version = false;
};

Options parse_options(const std::vector<std::string>& arguments) {
    Options options;
    bool only_files = false;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        const auto value = [&]() -> const std::string& {
            if (i + 1 == arguments.size() || arguments[i + 1].empty()) throw UsageError(argument + " needs a value");
            return arguments[++i];
        };
        if (only_files || argument.empty() || argument[0] != '-') {
            if (argument.empty()) throw UsageError("the name of the file is empty");
            if (!options.input.empty()) throw UsageError("only one file can be shown, got '" + options.input + "' and '" + argument + "'");
            options.input = argument;
        } else if (argument == "--") {
            only_files = true;
        } else if (argument == "--screenshot") {
            options.screenshot = value();
        } else if (argument == "--select") {
            options.selected = value();
        } else if (argument == "--size") {
            const std::string& size = value();
            const char* const end = size.data() + size.size();
            const auto width = std::from_chars(size.data(), end, options.width);
            const bool has_cross = width.ec == std::errc() && width.ptr != end && *width.ptr == 'x';
            const auto height = std::from_chars(has_cross ? width.ptr + 1 : end, end, options.height);
            namespace layout = nodewise::editor::layout;
            if (!has_cross || height.ec != std::errc() || height.ptr != end || options.width < layout::smallest_width ||
                options.height < layout::smallest_height || options.width > 8192 || options.height > 8192)
                throw UsageError("--size needs WIDTHxHEIGHT from " + std::to_string(layout::smallest_width) + "x" +
                                 std::to_string(layout::smallest_height) + " to 8192x8192, got '" + size + "'");
        } else if (argument == "--help" || argument == "-h") {
            options.help = true;
        } else if (argument == "--version") {
            options.version = true;
        } else {
            throw UsageError("unknown option '" + argument + "'");
        }
    }
    return options;
}

class Window {
public:
    Window(int width, int height, bool visible) {
        // A picture needs no screen, whatever SDL_VIDEODRIVER says.
        if (!visible) SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE);
        SDL_SetMainReady();
        if (SDL_Init(SDL_INIT_VIDEO) != 0) throw WindowError("cannot use the screen");
        if (visible && has_fallen_back_to_nothing()) {
            SDL_SetError("found no display; DISPLAY or WAYLAND_DISPLAY has to name one that answers");
            give_up("cannot open a window");
        }
        window_ = SDL_CreateWindow("nodewise editor", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, SDL_WINDOW_RESIZABLE);
        if (window_ == nullptr) give_up("cannot open a window");
        SDL_SetWindowMinimumSize(window_, nodewise::editor::layout::smallest_width, nodewise::editor::layout::smallest_height);
        SDL_StartTextInput();
    }
    ~Window() {
        SDL_DestroyWindow(window_);
        SDL_Quit();
    }
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void size(int& width, int& height) const { SDL_GetWindowSize(window_, &width, &height); }
    void set_title(const std::string& title) { SDL_SetWindowTitle(window_, title.c_str()); }

    void show(Canvas& canvas) {
        SDL_Surface* const picture = surface_of(canvas);
        const bool shown = SDL_BlitSurface(picture, nullptr, target(), nullptr) == 0 && SDL_UpdateWindowSurface(window_) == 0;
        SDL_FreeSurface(picture);
        if (!shown) throw WindowError("cannot draw into the window");
    }
    // What the window shows, as opposed to what should be there.
    Canvas content() {
        int width = 0;
        int height = 0;
        size(width, height);
        Canvas canvas(width, height);
        SDL_Surface* const picture = surface_of(canvas);
        SDL_SetSurfaceBlendMode(target(), SDL_BLENDMODE_NONE);
        const bool copied = SDL_BlitSurface(target(), nullptr, picture, nullptr) == 0;
        SDL_FreeSurface(picture);
        if (!copied) throw WindowError("cannot read the window");
        return canvas;
    }

private:
    // Without a display SDL can succeed with a driver whose windows nobody sees, and the program would wait for a user
    // who cannot reach it. Whoever names a driver in SDL_VIDEODRIVER gets that one or an error from SDL.
    static bool has_fallen_back_to_nothing() {
        const char* const chosen = SDL_GetHint(SDL_HINT_VIDEODRIVER);
        if (chosen != nullptr && *chosen != '\0') return false;
        const char* const driver = SDL_GetCurrentVideoDriver();
        return driver == nullptr || driver == std::string_view("offscreen") || driver == std::string_view("dummy");
    }
    [[noreturn]] static void give_up(const std::string& what) {
        const WindowError error(what);  // before SDL_Quit() forgets the reason
        SDL_Quit();
        throw error;
    }
    SDL_Surface* target() {
        SDL_Surface* const surface = SDL_GetWindowSurface(window_);
        if (surface == nullptr) throw WindowError("cannot draw into the window");
        return surface;
    }
    static SDL_Surface* surface_of(Canvas& canvas) {
        SDL_Surface* const surface = SDL_CreateRGBSurfaceWithFormatFrom(canvas.pixels(), canvas.width(), canvas.height(), 32,
                                                                        canvas.width() * 4, SDL_PIXELFORMAT_RGB888);
        if (surface == nullptr) throw WindowError("cannot make a picture");
        return surface;
    }

    SDL_Window* window_ = nullptr;
};

// Returns false when the program should end.
bool handle(const SDL_Event& event, Session& session) {
    const auto button = [&]() { return event.button.button == SDL_BUTTON_LEFT ? Button::left : Button::right; };
    const Spot spot{static_cast<double>(event.button.x), static_cast<double>(event.button.y)};
    switch (event.type) {
        case SDL_QUIT: return !session.may_close();
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) session.resize(event.window.data1, event.window.data2);
            break;
        case SDL_MOUSEMOTION: session.pointer_moves({static_cast<double>(event.motion.x), static_cast<double>(event.motion.y)}); break;
        case SDL_MOUSEBUTTONDOWN: session.button_down(spot, button()); break;
        case SDL_MOUSEBUTTONUP: session.button_up(spot, button()); break;
        case SDL_MOUSEWHEEL: {
            int x = 0;
            int y = 0;
            SDL_GetMouseState(&x, &y);
            session.wheel({static_cast<double>(x), static_cast<double>(y)}, event.wheel.y);
            break;
        }
        case SDL_TEXTINPUT: session.type(event.text.text); break;
        case SDL_DROPFILE:
            session.drop_file(event.drop.file);
            SDL_free(event.drop.file);
            break;
        case SDL_KEYDOWN: {
            const SDL_Keycode key = event.key.keysym.sym;
            const bool shift = (event.key.keysym.mod & KMOD_SHIFT) != 0;
            if ((event.key.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0) {
                if (key == SDLK_z) session.press(shift ? Key::redo : Key::undo);
                if (key == SDLK_y) session.press(Key::redo);
                if (key == SDLK_o) session.press(Key::open);
                if (key == SDLK_s) session.press(shift ? Key::save_as : Key::save);
                if (key == SDLK_q) return !session.may_close();
                break;
            }
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) session.press(Key::enter);
            if (key == SDLK_ESCAPE) session.press(Key::escape);
            if (key == SDLK_BACKSPACE) session.press(Key::backspace);
            if (key == SDLK_DELETE) session.press(Key::remove);
            if (key == SDLK_HOME) session.press(Key::fit);
            break;
        }
        default: break;
    }
    return true;
}

void serve(const Session::FileRequest& request, Session& session) {
    try {
        if (request.save) {
            app::Output output(request.path);
            output.write(session.netlist());
            output.finish();
            session.saved(request.path);
        } else {
            session.open(request.path, app::read_input(request.path, nodewise::ReadLimits{}.bytes));
        }
    } catch (const app::FileError& error) {
        session.report(error.what(), true);
    }
}

int run(const Options& options) {
    if (options.help || options.version) {
        app::Output output("");
        output.write(options.help ? usage_text : "nodewise-editor " + std::string(nodewise::version) + "\n");
        output.finish();
        return success;
    }
    Session session(options.width, options.height);
    if (!options.input.empty()) {
        const nodewise::ReadResult read = nodewise::read_netlist(app::read_input(options.input, nodewise::ReadLimits{}.bytes));
        for (const nodewise::Message& message : read.messages) std::cerr << nodewise::format_message(message, options.input) << "\n";
        if (!read.circuit) return wrong_netlist;
        session.show(nodewise::editor::Sheet(*read.circuit), options.input);
    }
    if (!options.selected.empty()) {
        const auto& symbols = session.sheet().symbols();
        const auto found = std::find_if(symbols.begin(), symbols.end(), [&](const nodewise::editor::Symbol& symbol) {
            return nodewise::fold_name(symbol.part.name) == nodewise::fold_name(options.selected);
        });
        if (found == symbols.end()) throw UsageError("--select: there is no part '" + options.selected + "'");
        session.select({static_cast<std::size_t>(found - symbols.begin()), std::nullopt});
    }

    Window window(options.width, options.height, options.screenshot.empty());
    std::string title;
    const auto draw = [&] {
        int width = 0;
        int height = 0;
        window.size(width, height);
        session.resize(width, height);
        Canvas canvas(width, height);
        session.draw(canvas);
        window.show(canvas);
        const std::string wanted = (session.has_changes() ? "* " : "") + session.path() + (session.path().empty() ? "" : " - ") + "nodewise editor";
        if (wanted != title) window.set_title(title = wanted);
    };
    draw();
    if (!options.screenshot.empty()) {
        const std::string picture = window.content().bitmap_file();
        app::Output output(options.screenshot);
        output.write(picture);
        output.finish();
        return success;
    }
    SDL_Event event;
    while (SDL_WaitEvent(&event) == 1) {
        // All that has happened meanwhile is handled before the next picture.
        do {
            if (!handle(event, session)) return success;
            if (const auto request = session.take_request()) serve(*request, session);
        } while (SDL_PollEvent(&event) == 1);
        draw();
    }
    throw WindowError("the window no longer answers");
}

}  // namespace

int main(int argc, char** argv) {
    app::install_signal_handlers();
    try {
        return run(parse_options(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc)));
    } catch (const UsageError& error) {
        std::cerr << "nodewise-editor: error: " << error.what() << "\nTry 'nodewise-editor --help'.\n";
        return wrong_usage;
    } catch (const app::FileError& error) {
        std::cerr << "nodewise-editor: error: " << error.what() << "\n";
        return file_failure;
    } catch (const nodewise::Error& error) {
        std::cerr << "nodewise-editor: error: " << error.what() << "\n";
        return wrong_netlist;
    } catch (const std::exception& error) {
        std::cerr << "nodewise-editor: error: " << error.what() << "\n";
        return no_window;
    }
}
