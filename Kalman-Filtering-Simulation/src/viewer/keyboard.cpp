#include "keyboard.hpp"

namespace kfs::viewer {

// key_help() describes the same keys. Holding a key down helps with zoom, speed and single steps, but a pause or a new
// start should happen once.

void typed(std::string_view text, bool held, Session& session) {
    for (const char c : text) {
        if (c >= '0' && c <= '9') {
            if (!held) session.choose_scenario(c == '0' ? 9 : static_cast<std::size_t>(c - '1'));
        } else if (c == ']') {
            session.apply(Command::faster);
        } else if (c == '[') {
            session.apply(Command::slower);
        } else if (c == '+' || c == '=') {  // '=': the same key as '+' on many keyboards, without shift
            session.apply(Command::zoom_in);
        } else if (c == '-') {
            session.apply(Command::zoom_out);
        }
    }
}

void pressed(char key, bool held, Session& session) {
    if (key == 'n') session.apply(Command::single_step);
    if (held) return;
    if (key == 'r') session.apply(Command::restart);
    if (key == ' ') session.apply(Command::toggle_pause);
    if (key == 'f') session.apply(Command::next_filter);
    if (key == 'h') session.apply(Command::toggle_help);
}

}  // namespace kfs::viewer
