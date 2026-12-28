#include "ui/commands.hpp"

#include <algorithm>

#include "term/text.hpp"

namespace ui {

const std::vector<Command>& commands() {
    static const std::vector<Command> list = {
        {CommandId::quit, "quit", {"q", "exit"}, "", "ends the program", false},
        {CommandId::trash, "rm", {"remove"}, "", "moves the selected or marked entries to the trash", true},
        {CommandId::remove, "delete", {}, "", "removes them for good, after a question", true},
        {CommandId::rename, "rename", {}, "NAME", "gives the entry a new name in this directory", true},
        {CommandId::make_directory, "mkdir", {}, "NAME", "creates a directory", true},
        {CommandId::make_file, "touch", {}, "NAME", "creates an empty file", true},
        {CommandId::copy, "cp", {}, "TARGET", "copies the selected or marked entries, into TARGET if that is a directory",
         true},
        {CommandId::move, "mv", {}, "TARGET", "moves them in the same way", true},
        {CommandId::change_directory, "cd", {}, "[PATH]", "goes to PATH, to the home directory, or back with -", false},
        {CommandId::permissions, "chmod", {}, "MODE", "sets the permissions: 644 or u+x,go-w", true},
        {CommandId::sort, "sort", {}, "KEY [reverse]", "sorts by name, bytes, size, time or type", false},
        {CommandId::set, "set", {}, "SETTING...", "hidden, dirsfirst, bytes; with \"no\" in front to switch off", false},
        {CommandId::open, "open", {}, "", "opens the entry with the program of the desktop (xdg-open)", true},
        {CommandId::edit, "edit", {}, "", "opens the entry with $VISUAL, $EDITOR or less", true},
        {CommandId::shell, "shell", {}, "", "starts a shell in this directory", true},
        {CommandId::undo, "undo", {}, "", "takes the last change back, like the key u", true},
        {CommandId::help, "help", {}, "[COMMAND]", "shows this help or explains one command", false},
        {CommandId::messages, "messages", {}, "", "shows earlier messages", false},
    };
    return list;
}

const Command* find_command(std::string_view name) {
    for (const Command& command : commands()) {
        if (command.name == name || std::count(command.others.begin(), command.others.end(), name) != 0) return &command;
    }
    return nullptr;
}

std::string_view similar_command(std::string_view name) {
    // The number of letters to insert, remove, replace or swap with a neighbour to get from one word to the other.
    const auto distance = [](std::string_view a, std::string_view b) {
        std::vector<std::vector<std::size_t>> cost(a.size() + 1, std::vector<std::size_t>(b.size() + 1));
        for (std::size_t i = 0; i <= a.size(); ++i) {
            for (std::size_t j = 0; j <= b.size(); ++j) {
                if (i == 0 || j == 0) {
                    cost[i][j] = i + j;
                    continue;
                }
                cost[i][j] = std::min({cost[i - 1][j] + 1, cost[i][j - 1] + 1, cost[i - 1][j - 1] + (a[i - 1] != b[j - 1])});
                if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                    cost[i][j] = std::min(cost[i][j], cost[i - 2][j - 2] + 1);
                }
            }
        }
        return cost[a.size()][b.size()];
    };
    if (name.size() > 32) return {};
    std::string_view best;
    std::size_t least = name.size() <= 3 ? 2 : 3;  // at this distance nothing is similar any more
    for (const Command& command : commands()) {
        std::vector<std::string_view> names = command.others;
        names.push_back(command.name);
        for (const std::string_view known : names) {
            if (known.size() < 2) continue;
            const std::size_t changes = distance(name, known);
            if (changes < least && changes < known.size()) {
                least = changes;
                best = known;
            }
        }
    }
    return best;
}

ParsedLine parse_line(std::string_view line) {
    ParsedLine parsed;
    const std::size_t begin = std::min(line.find_first_not_of(' '), line.size());
    const std::size_t space = line.find(' ', begin);
    parsed.name = line.substr(begin, space == std::string_view::npos ? space : space - begin);
    if (space != std::string_view::npos) parsed.argument = std::string(line.substr(space + 1));
    return parsed;
}

std::string unquoted(const std::string& argument) {
    const bool enclosed = argument.size() >= 2 && (argument[0] == '"' || argument[0] == '\'') && argument.back() == argument[0];
    return enclosed ? argument.substr(1, argument.size() - 2) : argument;
}

std::string quoted(const std::string& name) {
    const bool space_at_end = !name.empty() && (name.front() == ' ' || name.back() == ' ');
    return space_at_end || unquoted(name) != name ? "\"" + name + "\"" : name;
}

std::optional<std::vector<std::string>> split_words(std::string_view text) {
    std::vector<std::string> words;
    std::string word;
    bool in_word = false;
    char quote = 0;
    for (std::size_t at = 0; at < text.size(); ++at) {
        const char c = text[at];
        if (quote == '\'') {
            if (c == '\'') quote = 0;
            else word += c;
        } else if (c == '\\') {
            if (at + 1 == text.size()) return std::nullopt;
            const char next = text[at + 1];
            // Between double quotes only these four lose their meaning.
            if (quote == '"' && next != '"' && next != '\\' && next != '$' && next != '`') word += c;
            else word += text[++at];
            in_word = true;
        } else if (quote == '"') {
            if (c == '"') quote = 0;
            else word += c;
        } else if (c == '\'' || c == '"') {
            quote = c;
            in_word = true;
        } else if (c == ' ' || c == '\t' || c == '\n') {
            if (in_word) words.push_back(std::move(word));
            word.clear();
            in_word = false;
        } else {
            word += c;
            in_word = true;
        }
    }
    if (quote != 0) return std::nullopt;
    if (in_word) words.push_back(std::move(word));
    return words;
}

std::vector<std::string> help_lines(bool read_only) {
    std::vector<std::string> lines = {
        "Keys",
        "",
        "  Up Down, k j            select",
        "  PageUp PageDown         a page up or down",
        "  Home End, g G           first or last entry",
        "  Right Enter, l          open a directory, or a file with $VISUAL, $EDITOR or less",
        "  Left Backspace, h       parent directory",
        "  ~  -                    home directory, directory before",
        "  .                       show or hide entries that begin with a dot",
        "  /  n  N                 search; next and previous match",
        "  f                       show only entries that contain a text; Esc ends it",
        "  Space                   mark; the next command works on all marked entries",
        "  Esc                     cancel a running action, end the filter, remove the marks",
        "  r F5                    read the directory again",
        "  u                       take the last change back",
        "  s                       next order",
        "  :                       command line; Tab completes, Up and Down show earlier lines",
        "  ? F1                    this help",
        "  q Ctrl-C                end",
        "",
        "Signs behind a name",
        "",
        "  / directory   @ link   @! link that cannot be followed   * executable file",
        "  | pipe   = socket   # device   ? cannot be examined",
        "",
        "Commands",
        "",
    };
    for (const Command& command : commands()) {
        std::string names(command.name);
        for (const std::string_view other : command.others) names += ", " + std::string(other);
        if (!command.arguments.empty()) names += " " + std::string(command.arguments);
        const bool off = read_only && command.forbidden_when_read_only;
        lines.push_back("  " + term::pad_right(names, 22) + "  " + std::string(command.help) + (off ? " (switched off)" : ""));
    }
    lines.insert(lines.end(), {
        "",
        "Everything after the first space of a command is its argument, exactly as typed. Quotation marks around it",
        "allow spaces at its beginning and end.",
    });
    return lines;
}

}  // namespace ui
