#include "tools/command_line.hpp"

#include <algorithm>

namespace fm {

CommandLine::CommandLine(const std::vector<Option>& options, const std::vector<std::string>& arguments) {
    const auto store = [&](const Option& option, const std::string& value) {
        if (!values_.emplace(option.name, value).second && !option.value.empty()) throw UsageError("--" + option.name + " is given twice");
    };
    const auto finished = [&] { return has("help") || has("version"); };

    for (std::size_t i = 0; i < arguments.size() && !finished(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--") {
            operands_.insert(operands_.end(), arguments.begin() + static_cast<std::ptrdiff_t>(i) + 1, arguments.end());
            return;
        }
        if (argument.size() < 2 || argument[0] != '-') {
            operands_.push_back(argument);
            continue;
        }
        const auto next = [&](const std::string& shown) -> const std::string& {
            if (i + 1 >= arguments.size()) throw UsageError(shown + " needs a value");
            return arguments[++i];
        };
        // "-header" is another way to write "--header".
        const bool isLong = argument[1] == '-' || argument == "-header";
        if (isLong) {
            const std::string text = argument.substr(argument[1] == '-' ? 2 : 1);
            const std::size_t equals = text.find('=');
            const std::string name = text.substr(0, equals);
            const auto option = std::find_if(options.begin(), options.end(), [&](const Option& one) { return one.name == name; });
            if (option == options.end()) throw UsageError("there is no option " + argument.substr(0, argument.find('=')));
            if (option->value.empty()) {
                if (equals != std::string::npos) throw UsageError("--" + name + " takes no value");
                store(*option, "");
            } else {
                store(*option, equals != std::string::npos ? text.substr(equals + 1) : next("--" + name));
            }
            continue;
        }
        for (std::size_t k = 1; k < argument.size() && !finished(); ++k) {
            const auto option = std::find_if(options.begin(), options.end(), [&](const Option& one) { return one.letter != 0 && one.letter == argument[k]; });
            if (option == options.end()) throw UsageError("there is no option " + (argument.size() == 2 ? argument : "-" + argument.substr(k, 1) + " (in " + argument + ")"));
            if (option->value.empty()) {
                store(*option, "");
                continue;
            }
            store(*option, k + 1 < argument.size() ? argument.substr(k + 1) : next(argument.substr(0, 1) + argument[k]));
            break;
        }
    }
}

std::string CommandLine::value(const std::string& name, const std::string& otherwise) const {
    const auto found = values_.find(name);
    return found == values_.end() ? otherwise : found->second;
}

unsigned long long parseNumber(const std::string& text, const std::string& what, unsigned long long least, unsigned long long most, bool hex) {
    const bool isHex = hex && text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    const unsigned base = isHex ? 16 : 10;
    unsigned long long value = 0;
    bool good = !text.empty();
    for (std::size_t i = isHex ? 2 : 0; i < text.size() && good; ++i) {
        const char c = text[i];
        const unsigned digit = c >= '0' && c <= '9' ? static_cast<unsigned>(c - '0')
                               : c >= 'a' && c <= 'f' ? static_cast<unsigned>(c - 'a') + 10
                               : c >= 'A' && c <= 'F' ? static_cast<unsigned>(c - 'A') + 10
                                                      : 99;
        good = digit < base && digit <= most && value <= (most - digit) / base;
        value = value * base + digit;
    }
    if (!good || value < least)
        throw UsageError(what + " has to be a number from " + std::to_string(least) + " to " + std::to_string(most) + ", not \"" + text + "\"");
    return value;
}

std::string describe(const std::vector<Option>& options) {
    std::vector<std::string> heads;
    std::size_t width = 0;
    for (const Option& option : options) {
        heads.push_back(std::string("  ") + (option.letter != 0 ? std::string("-") + option.letter + ", " : "    ") + "--" + option.name +
                        (option.value.empty() ? "" : " " + option.value));
        width = std::max(width, heads.back().size());
    }
    std::string text;
    for (std::size_t i = 0; i < options.size(); ++i) {
        text += heads[i] + std::string(width + 2 - heads[i].size(), ' ');
        for (const char c : options[i].help) text += c == '\n' ? "\n" + std::string(width + 2, ' ') : std::string(1, c);
        text += "\n";
    }
    return text;
}

} // namespace fm
