// Starts the real program on a virtual display of its own, presses real keys and looks at the pixels of the window.
// What the window should show is calculated with the same Interface class and the same keys.
#include "interface.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace snake;
using Clock = std::chrono::steady_clock;
constexpr auto patience = std::chrono::seconds(10);

int failures = 0;
int checks = 0;

void check(bool good, const std::string& what)
{
    ++checks;
    if (!good) {
        ++failures;
        std::cout << "FAILED: " << what << std::endl;
    }
}

bool wait_until(const std::function<bool()>& condition)
{
    const auto limit = Clock::now() + patience;
    while (Clock::now() < limit) {
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

/// An X server without a screen.
class Server {
public:
    explicit Server(const char* program)
    {
        int ends[2];
        if (pipe(ends) != 0)
            return;
        process_ = fork();
        if (process_ == 0) {
#ifdef __linux__
            prctl(PR_SET_PDEATHSIG, SIGTERM); // no server remains if the test is killed
#endif
            close(ends[0]);
            const std::string number = std::to_string(ends[1]);
            const int nowhere = open("/dev/null", O_WRONLY);
            dup2(nowhere, STDERR_FILENO);
            execl(program, program, "-displayfd", number.c_str(), "-screen", "0", "1000x900x24", "-nolisten", "tcp",
                  "-noreset", static_cast<char*>(nullptr));
            _exit(127);
        }
        close(ends[1]);
        char byte;
        while (read(ends[0], &byte, 1) == 1 && byte != '\n')
            name_ += byte;
        close(ends[0]);
        if (!name_.empty())
            name_ = ":" + name_;
    }
    ~Server()
    {
        kill(process_, SIGTERM);
        waitpid(process_, nullptr, 0);
    }
    const std::string& name() const { return name_; }

private:
    pid_t process_ = -1;
    std::string name_;
};

/// The program, started from the root directory.
class Program {
public:
    Program(Display* display, const std::string& path, const std::vector<std::string>& arguments, const std::string& errors)
        : display_(display)
    {
        process_ = fork();
        if (process_ == 0) {
            if (chdir("/") != 0)
                _exit(126);
            const int file = open(errors.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            dup2(file, STDERR_FILENO);
            std::vector<char*> words = {const_cast<char*>(path.c_str())};
            for (const std::string& argument : arguments)
                words.push_back(const_cast<char*>(argument.c_str()));
            words.push_back(nullptr);
            execv(path.c_str(), words.data());
            _exit(127);
        }
        check(wait_until([&] { return find_window() || has_ended(); }) && window_ != 0, "a window called Snake appears");
    }
    ~Program()
    {
        if (!has_ended()) {
            kill(process_, SIGKILL);
            waitpid(process_, nullptr, 0);
        }
    }

    bool usable() const { return window_ != 0; }

    void press(KeySym key)
    {
        for (const int type : {KeyPress, KeyRelease}) {
            XEvent event{};
            event.xkey.type = type;
            event.xkey.display = display_;
            event.xkey.window = window_;
            event.xkey.root = DefaultRootWindow(display_);
            event.xkey.time = time_ += 20;
            event.xkey.same_screen = True;
            event.xkey.keycode = XKeysymToKeycode(display_, key);
            XSendEvent(display_, window_, False, type == KeyPress ? KeyPressMask : KeyReleaseMask, &event);
        }
        XFlush(display_);
    }

    void click(float x, float y)
    {
        XWarpPointer(display_, None, window_, 0, 0, 0, 0, static_cast<int>(x), static_cast<int>(y));
        for (const int type : {ButtonPress, ButtonRelease}) {
            XEvent event{};
            event.xbutton.type = type;
            event.xbutton.display = display_;
            event.xbutton.window = window_;
            event.xbutton.root = DefaultRootWindow(display_);
            event.xbutton.time = time_ += 20;
            event.xbutton.x = static_cast<int>(x);
            event.xbutton.y = static_cast<int>(y);
            event.xbutton.same_screen = True;
            event.xbutton.button = Button1;
            XSendEvent(display_, window_, False, type == ButtonPress ? ButtonPressMask : ButtonReleaseMask, &event);
        }
        XFlush(display_);
    }

    /// What the close button of a window does.
    void close_window()
    {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.window = window_;
        event.xclient.message_type = XInternAtom(display_, "WM_PROTOCOLS", False);
        event.xclient.format = 32;
        event.xclient.data.l[0] = static_cast<long>(XInternAtom(display_, "WM_DELETE_WINDOW", False));
        XSendEvent(display_, window_, False, NoEventMask, &event);
        XFlush(display_);
    }

    void resize(unsigned width, unsigned height)
    {
        XResizeWindow(display_, window_, width, height);
        XFlush(display_);
    }

    std::pair<int, int> size() const
    {
        XWindowAttributes attributes;
        XGetWindowAttributes(display_, window_, &attributes);
        return {attributes.width, attributes.height};
    }

    /// Waits until this pixel has this colour.
    bool shows(float x, float y, Colour colour)
    {
        return wait_until([&] { return pixel(static_cast<int>(x), static_cast<int>(y)) == colour; });
    }

    /// Returns the exit status, or -1.
    int wait_for_end()
    {
        wait_until([&] { return has_ended(); });
        return ended_ && WIFEXITED(status_) ? WEXITSTATUS(status_) : -1;
    }

private:
    bool has_ended()
    {
        if (!ended_)
            ended_ = waitpid(process_, &status_, WNOHANG) == process_;
        return ended_;
    }

    bool find_window()
    {
        Window root, parent, *children = nullptr;
        unsigned count = 0;
        if (!XQueryTree(display_, DefaultRootWindow(display_), &root, &parent, &children, &count))
            return false;
        for (unsigned i = 0; i < count; ++i) {
            char* name = nullptr;
            XWindowAttributes attributes;
            if (XFetchName(display_, children[i], &name) && name != nullptr && std::string(name) == "Snake"
                && XGetWindowAttributes(display_, children[i], &attributes) && attributes.map_state == IsViewable)
                window_ = children[i];
            if (name != nullptr)
                XFree(name);
        }
        if (children != nullptr)
            XFree(children);
        return window_ != 0;
    }

    Colour pixel(int x, int y)
    {
        const auto [width, height] = size();
        if (x < 0 || y < 0 || x >= width || y >= height)
            return {1, 2, 3, 4};
        XImage* image = XGetImage(display_, window_, x, y, 1, 1, AllPlanes, ZPixmap);
        if (image == nullptr)
            return {1, 2, 3, 4};
        const unsigned long value = XGetPixel(image, 0, 0);
        XDestroyImage(image);
        return {static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8),
                static_cast<std::uint8_t>(value), 255};
    }

    Display* display_;
    /// Every event is a little later than the one before: a release and a press at the same time would be a repeated key.
    Time time_ = 1000;
    pid_t process_ = -1;
    Window window_ = 0;
    bool ended_ = false;
    int status_ = 0;
};

const std::map<Key, KeySym> keys = {{Key::up, XK_Up},          {Key::down, XK_Down},   {Key::left, XK_Left},
                                    {Key::right, XK_Right},    {Key::confirm, XK_Return}, {Key::space, XK_space},
                                    {Key::pause, XK_p},        {Key::back, XK_Escape}};

/// The program together with a model that gets the same keys.
class Pair {
public:
    Pair(Display* display, const std::string& path, const std::vector<std::string>& arguments,
         const Interface::Start& start, const std::string& errors)
        : model(start, keeper), program(display, path, arguments, errors)
    {
        const auto [width, height] = program.size();
        model.resize(static_cast<float>(width), static_cast<float>(height));
    }

    void press(Key key)
    {
        model.press(key);
        program.press(keys.at(key));
    }

    /// The selected entry of the model must be selected in the window as well, the other ones must not.
    void check_entries(const std::string& where)
    {
        for (std::size_t i = 0; i < model.entries().size(); ++i) {
            const Rectangle area = model.entry_area(i);
            const bool good = program.shows(area.x + area.width * 0.95F, area.y + area.height / 2,
                                            i == model.selected() ? colours::selected_entry : colours::entry);
            check(good, where + ": colour of the entry " + model.entries()[i]);
            if (!good)
                return; // the other ones would only cost time
        }
    }

    Keeper keeper{std::nullopt};
    Interface model;
    Program program;
};

std::string text_of(const std::string& path)
{
    std::ifstream file(path);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

void check_status(Program& program, int wanted, const std::string& what, const std::string& errors)
{
    const int status = program.wait_for_end();
    check(status == wanted, what + ": status " + std::to_string(status) + ", should be " + std::to_string(wanted) + "\n"
                                + text_of(errors));
}

} // namespace

int main(int count, char** arguments)
{
    if (count != 3) {
        std::cerr << "usage: window_test PROGRAM XVFB\n";
        return 2;
    }
    const std::string path = std::filesystem::absolute(arguments[1]).string();
    std::string directory = (std::filesystem::temp_directory_path() / "snake-window-XXXXXX").string();
    if (mkdtemp(directory.data()) == nullptr) {
        std::perror(directory.c_str());
        return 2;
    }
    const std::string errors = directory + "/errors";
    setenv("XDG_DATA_HOME", directory.c_str(), 1);
    setenv("LOGNAME", "mira", 1);
    unsetenv("WAYLAND_DISPLAY");

    const Server server(arguments[2]);
    Display* display = server.name().empty() ? nullptr : XOpenDisplay(server.name().c_str());
    if (display == nullptr) {
        std::cout << "skipped: the virtual display does not start\n";
        std::filesystem::remove_all(directory);
        return 77;
    }
    setenv("DISPLAY", server.name().c_str(), 1);
    // If the program ends too early, its window is gone: a check reports that, the test goes on and cleans up.
    XSetErrorHandler([](Display*, XErrorEvent*) { return 0; });

    const std::vector<std::string> options = {"--seed", "3", "--size", "10x10", "--speed", "4", "--mute"};
    Interface::Start start;
    start.seed = 3;
    Field field;
    field.width = field.height = 10;
    start.field = field;
    start.steps_per_second = 4;
    start.mute = true;

    {
        Pair pair(display, path, options, start, errors);
        if (!pair.program.usable()) {
            std::cout << text_of(errors);
            std::filesystem::remove_all(directory);
            return 1;
        }
        check(pair.program.size() == std::pair(800, 800), "800 x 800 pixels");
        pair.check_entries("menu");
        for (int i = 0; i < 4; ++i) {
            pair.press(Key::down);
            pair.check_entries("menu, one further");
        }
        pair.press(Key::down);
        pair.press(Key::confirm);
        pair.check_entries("leaderboard");
        pair.press(Key::back); // the entry "Leaderboard" is still selected
        pair.press(Key::down);
        pair.press(Key::confirm);
        pair.check_entries("settings");
        for (int i = 0; i < 4; ++i)
            pair.press(Key::down);
        pair.press(Key::confirm);
        pair.check_entries("menu again");

        pair.program.resize(500, 640);
        pair.model.resize(500, 640);
        pair.check_entries("another size");

        pair.press(Key::confirm); // a new game, the snake waits
        const Rectangle head = pair.model.cell_area(pair.model.course()->head());
        check(pair.program.shows(head.x + head.width * 0.2F, head.y + head.height / 2, colours::head), "the head is light");
        const Rectangle food = pair.model.cell_area(*pair.model.course()->food());
        check(pair.program.shows(food.x + food.width / 2, food.y + food.height / 2, colours::food), "the food is red");
        const Rectangle tail = pair.model.cell_area(pair.model.course()->body()[2]);
        check(pair.program.shows(tail.x + tail.width / 2, tail.y + tail.height / 2, colours::body), "the body is green");

        pair.program.press(XK_w); // now it runs into the upper wall: the result page appears by itself
        const Interface::Start same = start;
        Interface result(same, pair.keeper);
        result.resize(500, 640);
        result.press(Key::confirm);
        result.press(Key::up);
        for (int i = 0; i < 50 && result.page() == Interface::Page::game; ++i)
            result.pass(0.2);
        const Rectangle again = result.entry_area(0);
        check(pair.program.shows(again.x + again.width * 0.95F, again.y + again.height / 2, colours::selected_entry),
              "the page with the result");
        std::this_thread::sleep_for(std::chrono::milliseconds(700)); // it takes no keys at first
        pair.program.press(XK_Escape);
        pair.model.press(Key::back);
        pair.model.press(Key::up);
        pair.model.press(Key::confirm);
        pair.check_entries("the menu after a game");

        for (int i = 0; i < 3; ++i)
            pair.press(Key::down);
        pair.press(Key::confirm);
        check_status(pair.program, 0, "the entry Exit", errors);
    }

    {
        Pair pair(display, path, options, start, errors);
        const Rectangle area = pair.model.entry_area(2);
        pair.program.click(area.x + 20, area.y + 20);
        pair.model.click(area.x + 20, area.y + 20);
        pair.check_entries("a click on Settings");
        const Rectangle exit = pair.model.entry_area(4);
        pair.program.click(exit.x + 20, exit.y + 20);
        pair.program.close_window();
        check_status(pair.program, 0, "closing after clicks", errors);
    }

    // Closing at every moment.
    const std::vector<std::pair<std::string, std::vector<KeySym>>> moments = {
        {"menu", {}},
        {"leaderboard", {XK_Down, XK_Return}},
        {"settings", {XK_Down, XK_Down, XK_Return, XK_Return}},
        {"waiting snake", {XK_Return}},
        {"game", {XK_Return, XK_a, XK_s, XK_d}},
        {"pause", {XK_Return, XK_Up, XK_p}},
        {"menu of the game", {XK_Return, XK_Up, XK_Escape}},
    };
    for (const auto& [name, presses] : moments) {
        Program program(display, path, {"--mute"}, errors);
        if (!program.usable())
            continue;
        for (const KeySym key : presses)
            program.press(key);
        program.close_window();
        check_status(program, 0, "closing the window: " + name, errors);
    }

    {
        // Without a sound device there is a note, and nothing else changes.
        Program program(display, path, {}, errors);
        program.press(XK_Down);
        program.press(XK_Return);
        program.close_window();
        check_status(program, 0, "with sound", errors);
        const std::string text = text_of(errors);
        check(text.empty() || text == "snake: note: there is no sound device, the game is silent\n",
              "only a note about the sound:\n" + text);
    }
    {
        // A list that cannot be written: the program goes on and says so with its status.
        std::filesystem::create_directories(directory + "/snake");
        std::ofstream(directory + "/snake/settings") << "rubbish";
        Program program(display, path, {"--mute"}, errors);
        std::filesystem::remove_all(directory + "/snake");
        std::ofstream(directory + "/snake") << "not a directory";
        for (const KeySym key : {XK_Down, XK_Down, XK_Return, XK_Return})
            program.press(key);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        program.close_window();
        check_status(program, 1, "settings that cannot be written", errors);
        check(text_of(errors).find("is damaged; it was renamed to settings.damaged") != std::string::npos,
              "a message about the damaged file");
    }
    {
        // A limit for the size of files is an error of writing as well, not the end of the program.
        std::filesystem::remove_all(directory + "/snake");
        rlimit before;
        getrlimit(RLIMIT_FSIZE, &before);
        const rlimit small = {10, before.rlim_max};
        setrlimit(RLIMIT_FSIZE, &small);
        Program program(display, path, {"--mute"}, errors);
        setrlimit(RLIMIT_FSIZE, &before);
        for (const KeySym key : {XK_Down, XK_Down, XK_Return, XK_Return})
            program.press(key);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        program.close_window();
        check_status(program, 1, "a limit for the size of files", errors);
    }
    XCloseDisplay(display);
    std::filesystem::remove_all(directory);
    std::cout << checks << " checks, " << failures << " failures" << std::endl;
    return failures == 0 ? 0 : 1;
}
