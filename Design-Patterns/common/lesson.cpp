#include "lesson.hpp"

#include "text.hpp"

#include <algorithm>

namespace patterns {

namespace {

constexpr std::size_t line_width = 80;

std::string section(const std::string& heading, const std::string& prose) {
    return '\n' + heading + '\n' + text::wrapped(prose, line_width, 2);
}

}  // namespace

std::string explain(const Category& category, const Lesson& lesson) {
    const Explanation& e = lesson.explanation;
    std::string result = lesson.title + " (" + category.name + ")\n";
    result += text::wrapped(e.intent, line_width, 0);
    result += section("Without the pattern", e.problem);

    result += "\nWho takes part\n";
    std::size_t names = 0;
    for (const auto& role : e.roles) names = std::max(names, role.first.size());
    for (const auto& [name, task] : e.roles) {
        const std::size_t indentation = names + 4;
        std::string lines = text::wrapped(task, line_width, indentation);
        lines.replace(0, indentation, "  " + text::padded(name, names + 2));
        result += lines;
    }

    result += section("When to use it", e.use);
    result += section("When not to use it", e.avoid);
    result += section("In modern C++", e.modern);

    std::string file = category.name + '/' + lesson.name;
    std::replace(file.begin(), file.end(), '-', '_');
    result += "\nRelated: " + e.related + '\n';
    result += "Source:  " + file + ".hpp\n         " + file + ".cpp\n";
    result += "Try it:  patterns run " + lesson.name + '\n';
    return result;
}

}  // namespace patterns
