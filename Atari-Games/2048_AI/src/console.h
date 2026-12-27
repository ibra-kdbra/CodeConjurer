#pragma once

#include <optional>
#include <string>

namespace ai2048 {

/// The picture for a window of this size: long lines are broken at blanks. If it does not fit all the same, there is only
/// a line that says so.
std::string fitted(const std::string& picture, int columns, int rows);

/// The terminal for "play" and "watch", or pipes in its place. In a terminal, keys arrive without Return and every
/// picture is drawn over the last one. The terminal is as before when the object is gone, while the program is
/// suspended with Ctrl-Z, and after the signals of interrupt.h.
class Console {
public:
    /// Without `reads_pipe`, standard input is only read if it is a terminal.
    explicit Console(bool reads_pipe);
    ~Console();
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;

    /// Standard output is a terminal, so pictures can be drawn over each other.
    bool draws() const { return draws_; }
    /// Standard input is a terminal.
    bool has_keyboard() const { return has_keyboard_; }

    /// The next byte. Nothing: after `milliseconds` (-1: no limit), when the picture has to be drawn again, after an
    /// interrupt, or at the end of the input.
    std::optional<unsigned char> read(int milliseconds);
    bool at_end() const { return at_end_; }

    /// Draws a picture; without a terminal the text is just written.
    void show(const std::string& picture);

private:
    void enter();
    void leave();
    /// True if something happened that needs a new picture: a changed window, or the program was suspended.
    bool looks_different();

    bool draws_ = false, has_keyboard_ = false, at_end_ = false;
    int width_ = 0, height_ = 0;
};

} // namespace ai2048
