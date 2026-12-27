#include "console.h"

#include "interrupt.h"

#include <algorithm>
#include <iostream>
#include <vector>

namespace ai2048 {

namespace {

/// Without the sequences for colours, which take no place.
int visible_length(const std::string& line)
{
    int length = 0;
    bool colour = false;
    for (const char sign : line) {
        if (colour)
            colour = sign != 'm';
        else if (sign == '\033')
            colour = true;
        else
            ++length;
    }
    return length;
}

} // namespace

std::string fitted(const std::string& picture, int columns, int rows)
{
    const auto width = static_cast<std::size_t>(columns < 1 ? 1 : columns);
    std::vector<std::string> lines;
    bool fits = true;
    for (std::size_t from = 0; from < picture.size() && fits;) {
        const std::size_t to = std::min(picture.find('\n', from), picture.size());
        std::string line = picture.substr(from, to - from);
        while (fits && visible_length(line) > columns) {
            const std::size_t blank = line.rfind(' ', width);
            fits = blank != std::string::npos && blank > 0 && line.find('\033') == std::string::npos;
            if (fits) {
                lines.push_back(line.substr(0, line.find_last_not_of(' ', blank) + 1));
                line.erase(0, std::min(line.find_first_not_of(' ', blank), line.size()));
            }
        }
        lines.push_back(line);
        from = to + 1;
    }
    if (!fits || lines.size() > static_cast<std::size_t>(rows < 1 ? 1 : rows))
        return std::string("The window is too small.").substr(0, width) + "\n";
    std::string text;
    for (const std::string& line : lines)
        text += line + "\n";
    return text;
}

} // namespace ai2048

#if defined(__unix__) || defined(__APPLE__)

#include <atomic>
#include <cerrno>
#include <csignal>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace ai2048 {

namespace {

constexpr int slice = 100; // milliseconds between two looks at the flags and the size of the window

termios before;
std::atomic<bool> suspend_wanted{false}, continued{false};

/// What has to be repaired at the end.
std::atomic<bool> second_screen{false}, single_keys{false};

constexpr char to_first_screen[] = "\033[?25h\033[?1049l";

extern "C" void on_suspend(int) { suspend_wanted = true; }
extern "C" void on_continue(int) { continued = true; }

/// Runs in a signal handler.
void repair()
{
    if (second_screen && write(STDOUT_FILENO, to_first_screen, sizeof to_first_screen - 1) < 0) {
        // The terminal has gone.
    }
    if (single_keys)
        tcsetattr(STDIN_FILENO, TCSANOW, &before);
}

} // namespace

Console::Console(bool reads_pipe)
    : draws_(isatty(STDOUT_FILENO) != 0), has_keyboard_(isatty(STDIN_FILENO) != 0 && tcgetattr(STDIN_FILENO, &before) == 0),
      at_end_(!has_keyboard_ && !reads_pipe)
{
    if (draws_ || has_keyboard_) {
        std::signal(SIGTSTP, on_suspend);
        std::signal(SIGCONT, on_continue);
        before_sudden_end(repair);
    }
    enter();
}

Console::~Console()
{
    leave();
    if (draws_ || has_keyboard_) {
        before_sudden_end(nullptr);
        std::signal(SIGTSTP, SIG_DFL);
        std::signal(SIGCONT, SIG_DFL);
    }
}

void Console::enter()
{
    if (has_keyboard_) {
        // Signals of the keyboard stay on, so that Ctrl-C also ends a long calculation.
        termios keys = before;
        keys.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
        keys.c_cc[VMIN] = 1;
        keys.c_cc[VTIME] = 0;
        single_keys = true;
        tcsetattr(STDIN_FILENO, TCSADRAIN, &keys);
    }
    if (draws_) // Asking for the second screen again would replace the stored place of the cursor.
        std::cout << (second_screen.exchange(true) ? "" : "\033[?1049h") << "\033[?25l" << std::flush;
}

void Console::leave()
{
    if (draws_)
        std::cout << to_first_screen << std::flush;
    second_screen = false;
    if (has_keyboard_)
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &before);
    single_keys = false;
}

bool Console::looks_different()
{
    if (suspend_wanted.exchange(false)) {
        leave();
        std::signal(SIGTSTP, SIG_DFL);
        kill(0, SIGTSTP); // the whole job, as the terminal would do it
        std::signal(SIGTSTP, on_suspend);
        continued = true;
    }
    bool different = false;
    if (continued.exchange(false)) {
        enter();
        different = true;
    }
    winsize size;
    if (draws_ && ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && (size.ws_col != width_ || size.ws_row != height_)) {
        different = different || width_ != 0;
        width_ = size.ws_col;
        height_ = size.ws_row;
    }
    return different;
}

std::optional<unsigned char> Console::read(int milliseconds)
{
    for (int waited = 0; !interrupted;) {
        if (looks_different())
            return std::nullopt;
        const int wait = milliseconds < 0 ? slice : std::min(slice, milliseconds - waited);
        pollfd input = {at_end_ ? -1 : STDIN_FILENO, POLLIN, 0};
        const int ready = poll(&input, 1, wait);
        if (ready > 0) {
            unsigned char byte;
            const ssize_t count = ::read(STDIN_FILENO, &byte, 1);
            if (count == 1)
                return byte;
            if (count == 0 || errno != EINTR) {
                at_end_ = true;
                return std::nullopt;
            }
        }
        waited += wait;
        if (milliseconds >= 0 && waited >= milliseconds)
            break;
    }
    return std::nullopt;
}

void Console::show(const std::string& picture)
{
    if (!draws_) {
        std::cout << picture << std::flush;
        return;
    }
    looks_different();
    const bool size_known = width_ > 0 && height_ > 0;
    const std::string shown = size_known ? fitted(picture, width_, height_) : picture;
    // Every line is cleared before it is written: after a sign in the last column some terminals would clear this sign.
    std::string text = "\033[H\033[K";
    int lines = 0;
    for (const char sign : shown) {
        if (sign != '\n')
            text += sign;
        else if (!size_known || ++lines < height_) // a new line below the last one would move the picture up
            text += "\r\n\033[K";
    }
    if (!size_known || lines < height_)
        text += "\033[J";
    std::cout << text << std::flush;
}

} // namespace ai2048

#else

#include <chrono>
#include <cstdio>
#include <thread>

namespace ai2048 {

// Without the functions of a Unix terminal everything works as with pipes: keys need Return, pictures follow each other.

Console::Console(bool reads_pipe) : at_end_(!reads_pipe) { enter(); }
Console::~Console() { leave(); }
void Console::enter() {}
void Console::leave() {}
bool Console::looks_different() { return false; }

std::optional<unsigned char> Console::read(int milliseconds)
{
    if (at_end_ || milliseconds >= 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds < 0 ? 100 : milliseconds));
        return std::nullopt;
    }
    const int byte = std::getchar();
    if (byte != EOF)
        return static_cast<unsigned char>(byte);
    at_end_ = true;
    return std::nullopt;
}

void Console::show(const std::string& picture) { std::cout << picture << std::flush; }

} // namespace ai2048

#endif
