// Questions in the terminal. They are written to standard error and read from standard input.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cgen {

// One line of a menu.
struct MenuEntry {
    std::string text;  // what is shown and accepted as answer
    std::string note;  // an explanation behind it
    std::string other = "";  // a second spelling that is accepted, for example "17" for "C++17"
};

// Finds the entry that an answer means: its number, its text, or the beginning of the text if
// only one entry fits. Case makes no difference. Throws std::invalid_argument with the reason.
std::size_t choose_entry(const std::vector<MenuEntry>& entries, std::string_view answer);

// Checks an answer and returns the reason why it cannot be used.
using LineCheck = std::function<std::optional<std::string>(const std::string&)>;

// The questions. All of them throw Failure at the end of the input, and none is repeated
// without a new answer.
class Prompt {
public:
    // An empty answer means the default. The default is shown in brackets if it is not empty.
    std::string ask_line(const std::string& question, const std::string& default_answer, const LineCheck& check);
    std::size_t ask_choice(const std::string& question, const std::vector<MenuEntry>& entries,
                           std::size_t default_entry);
    // Reads one key; the return key means yes.
    bool ask_yes(const std::string& question);

    void show(const std::string& text);

private:
    std::string read_line();

    std::string rest_;  // input behind the last line end
};

}  // namespace cgen
