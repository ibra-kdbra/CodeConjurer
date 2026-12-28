#include "options.hpp"

#include "errors.hpp"
#include "text.hpp"

#include <algorithm>
#include <stdexcept>

namespace patterns {

namespace {

std::string range(Limits limits) {
    return std::to_string(limits.smallest) + " to " + std::to_string(limits.largest);
}

/// "--width N" or "--trace"
std::string usage(const Option& option) {
    return "--" + option.name + (option.placeholder.empty() ? "" : " " + option.placeholder);
}

}  // namespace

Option Option::flag(std::string name, std::string help) {
    return {std::move(name), "", std::move(help), std::nullopt, std::nullopt, false};
}

Option Option::text(std::string name, std::string placeholder, std::string help) {
    return {std::move(name), std::move(placeholder), std::move(help), std::nullopt, std::nullopt, false};
}

Option Option::number(std::string name, std::string help, Limits limits) {
    return {std::move(name), "N", std::move(help), std::nullopt, limits, false};
}

Option Option::with_default(std::string value) && {
    fallback = std::move(value);
    return std::move(*this);
}

Option Option::repeated() && {
    repeatable = true;
    return std::move(*this);
}

Options Options::parse(const std::vector<Option>& known, const std::vector<std::string>& arguments) {
    Options result;
    for (const Option& option : known) {
        if (option.fallback) result.fallbacks_[option.name] = *option.fallback;
    }
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument.compare(0, 2, "--") != 0) throw UsageError("unexpected argument " + text::quoted(argument));
        const std::size_t equals = argument.find('=');
        const std::string name = argument.substr(2, equals == std::string::npos ? equals : equals - 2);
        const auto option =
            std::find_if(known.begin(), known.end(), [&](const Option& candidate) { return candidate.name == name; });
        if (option == known.end()) throw UsageError("unknown option " + text::quoted("--" + name));

        std::string value;
        if (option->placeholder.empty()) {
            if (equals != std::string::npos) throw UsageError("option --" + name + " takes no value");
        } else if (equals != std::string::npos) {
            value = argument.substr(equals + 1);
        } else if (i + 1 < arguments.size()) {
            value = arguments[++i];
        } else {
            throw UsageError("option --" + name + " needs a value: " + usage(*option));
        }
        if (option->limits) checked_number(name, value, *option->limits);

        std::vector<std::string>& values = result.values_[name];
        if (!values.empty() && !option->repeatable) throw UsageError("option --" + name + " is given twice");
        values.push_back(std::move(value));
    }
    return result;
}

const std::string& Options::text(const std::string& name) const {
    const auto value = values_.find(name);
    if (value != values_.end()) return value->second.front();
    const auto fallback = fallbacks_.find(name);
    if (fallback != fallbacks_.end()) return fallback->second;
    throw std::logic_error("option --" + name + " has neither a value nor a default");
}

long long Options::number(const std::string& name) const {
    const auto value = text::whole_number(text(name));
    if (!value) throw std::logic_error("option --" + name + " is not a number");
    return *value;
}

std::vector<std::string> Options::all(const std::string& name) const {
    const auto values = values_.find(name);
    return values == values_.end() ? std::vector<std::string>() : values->second;
}

std::string describe(const std::vector<Option>& options) {
    std::size_t width = 0;
    for (const Option& option : options) width = std::max(width, usage(option).size());
    std::string result;
    for (const Option& option : options) {
        std::string line = option.help;
        std::vector<std::string> remarks;
        if (option.limits) remarks.push_back(range(*option.limits));
        if (option.fallback) remarks.push_back("default: " + *option.fallback);
        if (option.repeatable) remarks.emplace_back("may be repeated");
        if (!remarks.empty()) line += " (" + text::joined(remarks) + ")";

        const std::size_t indentation = width + 4;
        std::string lines = text::wrapped(line, 80, indentation);
        lines.replace(0, indentation, "  " + text::padded(usage(option), width + 2));
        result += lines;
    }
    return result;
}

long long checked_number(const std::string& option, const std::string& value, Limits limits) {
    const auto number = text::whole_number(value);
    if (!number || *number < limits.smallest || *number > limits.largest) {
        throw UsageError("option --" + option + ": " + text::quoted(value) + " is not a whole number from " +
                         range(limits));
    }
    return *number;
}

std::pair<int, int> checked_pair(const std::string& option, const std::string& value, char mark, Limits first,
                                 Limits second) {
    const std::size_t middle = value.find(mark);
    if (middle != std::string::npos) {
        const auto a = text::whole_number(value.substr(0, middle));
        const auto b = text::whole_number(value.substr(middle + 1));
        if (a && b && *a >= first.smallest && *a <= first.largest && *b >= second.smallest && *b <= second.largest) {
            return {static_cast<int>(*a), static_cast<int>(*b)};
        }
    }
    throw UsageError("option --" + option + ": " + text::quoted(value) + " is not of the form A" + mark +
                     "B with A from " + range(first) + " and B from " + range(second));
}

}  // namespace patterns
