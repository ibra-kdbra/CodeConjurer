#include "options.hpp"

#include <optional>

#include "term/text.hpp"

namespace app {

ParsedOptions parse_options(const std::vector<std::string>& arguments) {
    ParsedOptions parsed;
    Options& options = parsed.options;
    bool path_given = false;
    bool only_paths = false;
    const auto fail = [&](const std::string& error) {
        parsed.error = term::visible(error);
        return parsed;
    };

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string& argument = arguments[index];
        if (only_paths || argument.empty() || argument[0] != '-' || argument == "-") {
            if (argument.empty()) return fail("the path is empty");
            if (path_given) return fail("more than one path: \"" + argument + "\"");
            options.path = argument;
            path_given = true;
            continue;
        }
        if (argument == "--") {
            only_paths = true;
            continue;
        }

        // A value stands behind = or is the next argument.
        const std::size_t equals = argument.compare(0, 2, "--") == 0 ? argument.find('=') : std::string::npos;
        const std::string name = argument.substr(0, equals);
        const auto value = [&]() -> std::optional<std::string> {
            if (equals != std::string::npos) return argument.substr(equals + 1);
            if (index + 1 == arguments.size()) return std::nullopt;
            return arguments[++index];
        };
        if (name == "--sort") {
            const auto text = value();
            if (!text) return fail("--sort needs a value");
            const auto by = files::parse_sort(*text);
            if (!by) return fail("--sort: \"" + *text + "\" is none of name, bytes, size, time, type");
            options.order.by = *by;
            continue;
        }
        if (name == "--cwd-file") {
            const auto text = value();
            if (!text || text->empty()) return fail("--cwd-file needs the name of a file");
            options.cwd_file = *text;
            continue;
        }
        if (equals != std::string::npos && (name == "--all" || name == "--reverse" || name == "--read-only")) {
            return fail(name + " takes no value");
        }
        if (argument == "-a" || argument == "--all") {
            options.show_hidden = true;
        } else if (argument == "--no-hidden") {
            options.show_hidden = false;
        } else if (argument == "--reverse") {
            options.order.reversed = true;
        } else if (argument == "--no-color") {
            options.no_color = true;
        } else if (argument == "--read-only") {
            options.read_only = true;
        } else if (argument == "-h" || argument == "--help") {
            options.help = true;
        } else if (argument == "--version") {
            options.version = true;
        } else {
            return fail("unknown option \"" + argument + "\"");
        }
    }
    return parsed;
}

std::string help_text() {
    return "Usage: tfm [OPTIONS] [PATH]\n"
           "\n"
           "Shows PATH, or the current directory, in three columns: the parent directory, the\n"
           "directory itself and what is behind the selected entry. If PATH is a file, it is\n"
           "selected in its directory. The key ? shows all keys and commands.\n"
           "\n"
           "  -a, --all          show entries that begin with a dot (default)\n"
           "      --no-hidden    hide them; the key . changes this\n"
           "      --sort KEY     name (default), bytes, size, time or type\n"
           "      --reverse      reverse the order\n"
           "      --cwd-file FILE\n"
           "                     write the last directory to FILE at the end\n"
           "      --no-color     no colours; NO_COLOR has the same effect\n"
           "      --read-only    switch off everything that changes something\n"
           "  -h, --help         show this help\n"
           "      --version      show the version\n"
           "\n"
           "Status: 0 normal end, 1 the program could not go on, 2 wrong use.\n";
}

}  // namespace app
