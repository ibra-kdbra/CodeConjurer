// The connection to a real terminal: its settings, its size, its input, and the signals that concern it.
#pragma once

#include <termios.h>

#include <chrono>
#include <string_view>
#include <vector>

#include "term/keys.hpp"

namespace term {

struct Size {
    int rows = 24;
    int columns = 80;
};

inline constexpr Size largest_size{500, 2000};

// What has happened while the program was waiting.
struct Happened {
    std::vector<Key> keys;
    bool resized = false;    // or the program was continued after a stop: the picture has to be drawn again
    bool woken = false;      // wake() was called
    int signal = 0;          // SIGINT, SIGTERM or SIGHUP
    bool suspend = false;    // Ctrl-Z
    bool closed = false;     // there is no terminal any more
};

// Takes over the terminal and gives it back in the destructor, before a stop with Ctrl-Z, and even when the program
// crashes. There can be only one session at a time.
class Session {
public:
    // Throws std::system_error if the settings cannot be read, for example because there is no terminal.
    Session(int input, int output);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // At most `largest_size`; what is beyond it stays empty.
    Size size() const;

    // Waits until something happens, at most until `deadline`.
    Happened wait(std::chrono::steady_clock::time_point deadline);

    // Returns false if the terminal does not take the bytes any more, or if it was not taken again because the program
    // was asked to end.
    bool write(std::string_view bytes);

    // True as soon as SIGINT, SIGTERM or SIGHUP has arrived.
    bool asked_to_end() const;

    // Gives the terminal back for a while and takes it again, for example to run another program in it.
    void leave();
    void enter();
    // Does what Ctrl-Z usually does and returns when the program is continued. If it was asked to end in the meantime,
    // the terminal is not taken again.
    void suspend();

private:
    void collect_signals(Happened& happened);

    int input_;
    int output_;
    bool active_ = false;
    termios before_{};
    KeyDecoder decoder_;
    std::chrono::steady_clock::time_point last_input_{};
};

// Ends a running or the next Session::wait(). May be called from any thread.
void wake();

}  // namespace term
