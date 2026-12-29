#include "app/prompt.hpp"

#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <stdexcept>

#include "app/signals.hpp"
#include "core/errors.hpp"
#include "core/options.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

// Leaves the line of the question, so that the message begins at the left.
[[noreturn]] void end_of_input() {
    Prompt().show("\n");
    throw Failure("the input ended before all questions were answered");
}

// Appends what is there on standard input; waits if there is nothing.
void read_input(std::string& target) {
    pollfd input{STDIN_FILENO, POLLIN, 0};
    wait_for(&input, 1);
    char buffer[4096];
    ssize_t count = 0;
    do {
        count = read(STDIN_FILENO, buffer, sizeof buffer);
    } while (count < 0 && errno == EINTR);
    if (count <= 0) {  // a terminal that was closed gives an error
        end_of_input();
    }
    target.append(buffer, static_cast<std::size_t>(count));
}

// Makes single keys readable without the return key, and restores the terminal.
class SingleKeys {
public:
    SingleKeys() {
        active_ = tcgetattr(STDIN_FILENO, &before_) == 0;
        if (active_) {
            termios changed = before_;
            changed.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);  // ISIG stays: Ctrl-C works
            changed.c_cc[VMIN] = 1;
            changed.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSANOW, &changed);
        }
    }
    SingleKeys(const SingleKeys&) = delete;
    SingleKeys& operator=(const SingleKeys&) = delete;
    ~SingleKeys() {
        if (active_) {
            tcsetattr(STDIN_FILENO, TCSANOW, &before_);
        }
    }

private:
    termios before_{};
    bool active_ = false;
};

}  // namespace

std::size_t choose_entry(const std::vector<MenuEntry>& entries, std::string_view answer) {
    if (!answer.empty() && std::all_of(answer.begin(), answer.end(), is_digit) && answer.front() != '0' &&
        answer.size() < 4) {
        const auto number = static_cast<std::size_t>(std::stoul(std::string(answer)));
        if (number <= entries.size()) {
            return number - 1;
        }
    }
    const std::string wanted = to_lower(answer);
    std::vector<std::size_t> matches;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::string text = to_lower(entries[i].text);
        if (text == wanted || (!entries[i].other.empty() && to_lower(entries[i].other) == wanted)) {
            return i;
        }
        if (!wanted.empty() && text.compare(0, wanted.size(), wanted) == 0) {
            matches.push_back(i);
        }
    }
    if (matches.empty()) {
        throw std::invalid_argument(quoted(answer.substr(0, 80)) + " is not in the list; type a number from 1 to " +
                                    std::to_string(entries.size()) + " or the text of an entry");
    }
    if (matches.size() > 1) {
        throw std::invalid_argument(quoted(answer) + " fits to " + entries[matches[0]].text + " and " +
                                    entries[matches[1]].text);
    }
    return matches.front();
}

void Prompt::show(const std::string& text) {
    std::string_view rest = text;
    while (!rest.empty()) {
        const ssize_t written = write(STDERR_FILENO, rest.data(), rest.size());
        if (written < 0 && errno != EINTR) {
            throw Failure(std::string("the terminal cannot be written: ") + std::strerror(errno));
        }
        rest.remove_prefix(written < 0 ? 0 : static_cast<std::size_t>(written));
    }
}

// Returns a line without its end. A line that is much too long is not stored completely.
std::string Prompt::read_line() {
    constexpr std::size_t limit = 4 * max_answer_bytes;
    std::string line;
    for (;;) {
        const std::size_t end = rest_.find('\n');
        line.append(rest_, 0, std::min(end, limit - line.size()));
        if (end != std::string::npos) {
            rest_.erase(0, end + 1);
            return line;
        }
        rest_.clear();
        read_input(rest_);
    }
}

std::string Prompt::ask_line(const std::string& question, const std::string& default_answer,
                             const LineCheck& check) {
    for (;;) {
        show(question + (default_answer.empty() ? "" : " [" + default_answer + "]") + ": ");
        const std::string line = read_line();
        std::string answer(trim(line));
        std::optional<std::string> problem = problem_with_line(answer, max_answer_bytes);
        if (problem) {
            problem = "the answer cannot be used: " + *problem;
        } else {
            if (answer.empty()) {
                answer = default_answer;
            }
            problem = check(answer);
        }
        if (!problem) {
            return answer;
        }
        show("  " + *problem + "\n");
    }
}

std::size_t Prompt::ask_choice(const std::string& question, const std::vector<MenuEntry>& entries,
                               std::size_t default_entry) {
    std::size_t width = 0;
    for (const MenuEntry& entry : entries) {
        width = std::max(width, entry.text.size());
    }
    std::string menu = question + "\n";
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::string number = std::to_string(i + 1);
        std::string line = "  " + std::string(number.size() < 2 ? 1 : 0, ' ') + number + ") " + entries[i].text;
        if (!entries[i].note.empty()) {
            line += std::string(width - entries[i].text.size() + 2, ' ') + entries[i].note;
        }
        menu += line + (i == default_entry ? " (default)" : "") + "\n";
    }
    show(menu);
    std::size_t result = default_entry;
    ask_line("Choice", std::to_string(default_entry + 1), [&](const std::string& answer) -> std::optional<std::string> {
        try {
            result = choose_entry(entries, answer);
            return std::nullopt;
        } catch (const std::invalid_argument& error) {
            return error.what();
        }
    });
    return result;
}

bool Prompt::ask_yes(const std::string& question) {
    const SingleKeys single_keys;
    for (;;) {
        show(question + " [Y/n] ");
        if (rest_.empty()) {
            read_input(rest_);
        }
        const char key = rest_.front();
        rest_.clear();
        const bool yes = key == 'y' || key == 'Y' || key == '\n' || key == '\r';
        if (yes || key == 'n' || key == 'N') {
            show(yes ? "yes\n" : "no\n");
            return yes;
        }
        if (key == '\x04') {  // Ctrl-D is an ordinary key here
            end_of_input();
        }
        show("\n  press y or n\n");
    }
}

}  // namespace cgen
