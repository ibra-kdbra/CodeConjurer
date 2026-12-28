// The commands of the command line: their names, their help, and how a line is taken apart.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ui {

enum class CommandId {
    quit, trash, remove, rename, make_directory, make_file, copy, move, change_directory, permissions, sort, set, open,
    edit, shell, undo, help, messages
};

struct Command {
    CommandId id;
    std::string_view name;
    std::vector<std::string_view> others;  // further names
    std::string_view arguments;
    std::string_view help;
    bool forbidden_when_read_only;
};

const std::vector<Command>& commands();
const Command* find_command(std::string_view name);
// The known name that looks most like this one; empty if none is similar.
std::string_view similar_command(std::string_view name);

struct ParsedLine {
    std::string name;
    std::optional<std::string> argument;  // everything after the first space, exactly as typed
};
ParsedLine parse_line(std::string_view line);

// Removes quotation marks that enclose the whole text.
std::string unquoted(const std::string& argument);
// The opposite: a text for which unquoted() returns `name`. Quotation marks are added only if they are necessary.
std::string quoted(const std::string& name);
// Separates words by the rules of a shell: '...', "..." and \. Nothing if a quotation mark is missing.
std::optional<std::vector<std::string>> split_words(std::string_view text);

// The lines of the help.
std::vector<std::string> help_lines(bool read_only);

}  // namespace ui
