// Takes the terminal, shows what arrives, and ends in the way the first argument asks for.
#include <signal.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "term/painter.hpp"
#include "term/session.hpp"
#include "term/text.hpp"

namespace {

std::string describe(const term::Key& key) {
    static const char* const names[] = {"character", "control", "paste", "enter",   "tab",       "backspace",
                                        "escape",    "up",      "down",  "left",    "right",     "home",
                                        "end",       "page_up", "page_down", "insert", "erase",  "function"};
    std::string text = names[static_cast<int>(key.name)];
    if (!key.text.empty()) text += ":" + key.text;
    if (key.number != 0) text += ":" + std::to_string(key.number);
    return text;
}

int use_terminal(const std::string& way) {
    term::Session session(STDIN_FILENO, STDOUT_FILENO);
    term::Painter painter(term::ColorDepth::basic);
    std::string line = "ready";
    for (;;) {
        const term::Size size = session.size();
        term::Canvas canvas(size.rows, size.columns);
        canvas.write(0, 0, line);
        canvas.write(1, 0, std::to_string(size.rows) + "x" + std::to_string(size.columns));
        if (!session.write(painter.show(canvas)) && !session.asked_to_end()) return 1;

        const term::Happened happened = session.wait(std::chrono::steady_clock::now() + std::chrono::hours(1));
        if (happened.closed) return 7;
        if (happened.signal != 0) return 10 + happened.signal;
        if (happened.suspend) session.suspend();
        if (happened.resized || happened.suspend) painter.forget();
        for (const term::Key& key : happened.keys) {
            line = describe(key);
            if (!key.is('!')) continue;
            if (way == "throw") throw std::runtime_error("on purpose");
            if (way == "abort") std::abort();
            if (way == "crash") raise(SIGSEGV);
            if (way == "flood") {
                session.write(std::string(1 << 20, 'x'));
                break;
            }
            return 0;
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return use_terminal(argc > 1 ? argv[1] : "");
    } catch (const std::exception&) {
        return 3;
    }
}
