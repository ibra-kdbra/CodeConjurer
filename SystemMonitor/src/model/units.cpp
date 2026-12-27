#include "model/units.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace model {
namespace {

bool needs_no_quotes(char c) {
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    return letter || static_cast<unsigned char>(c) >= 0x80 ||
           std::string_view("_-+=:,./@%").find(c) != std::string_view::npos;
}

}  // namespace

std::string duration_text(std::optional<double> seconds) {
    if (!seconds || !(*seconds >= 0) || *seconds > 1e15) return unknown;
    const auto whole = static_cast<unsigned long long>(*seconds);
    const unsigned long long days = whole / 86400;
    char buffer[48];
    if (days > 0) {
        std::snprintf(buffer, sizeof buffer, "%llud %02llu:%02llu:%02llu", days, whole / 3600 % 24, whole / 60 % 60,
                      whole % 60);
    } else {
        std::snprintf(buffer, sizeof buffer, "%02llu:%02llu:%02llu", whole / 3600, whole / 60 % 60, whole % 60);
    }
    return buffer;
}

std::string memory_text(std::optional<std::uint64_t> bytes) {
    if (!bytes) return unknown;
    double value = static_cast<double>(*bytes) / 1024;
    std::size_t unit = 0;
    constexpr std::string_view units = "KMGTPE";
    // Compared with the rounded value, so that nothing is written as 1024M or 100.0G.
    while (value >= 1023.5 && unit + 1 < units.size()) {
        value /= 1024;
        ++unit;
    }
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, value < 99.95 ? "%.1f%c" : "%.0f%c", value, units[unit]);
    return buffer;
}

std::string amount_text(std::optional<std::uint64_t> used, std::optional<std::uint64_t> total) {
    return used || total ? memory_text(used) + " of " + memory_text(total) : unknown;
}

std::string percent_text(std::optional<double> percent) {
    if (!percent) return unknown;
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.1f", std::clamp(*percent, 0.0, 1e9));
    return buffer;
}

std::string cores_text(double cores) {
    // Three digits that count: containers often get a small part of a core, and 0.0 would look like nothing at all.
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, cores < 100 ? "%.3g" : "%.0f", std::min(cores, 1e9));
    return buffer + std::string(cores == 1 ? " core" : " cores");
}

std::string load_text(const std::optional<std::array<double, 3>>& load) {
    if (!load) return unknown;
    std::string text;
    for (const double average : *load) {
        char buffer[32];
        std::snprintf(buffer, sizeof buffer, "%.2f", std::min(average, 1e9));
        if (!text.empty()) text += ' ';
        text += buffer;
    }
    return text;
}

std::string quoted_argument(const std::string& argument) {
    if (!argument.empty() && std::all_of(argument.begin(), argument.end(), needs_no_quotes)) return argument;
    if (argument.find('\'') == std::string::npos) return "'" + argument + "'";
    // Inside double quotes these characters keep a meaning.
    if (argument.find_first_of("\"$`\\!") == std::string::npos) return "\"" + argument + "\"";
    std::string text = "'";
    for (const char c : argument) {
        if (c == '\'') {
            text += "'\\''";
        } else {
            text += c;
        }
    }
    return text + "'";
}

std::string command_text(const std::vector<std::string>& arguments, const std::string& name) {
    if (arguments.empty()) return "[" + name + "]";
    // A server that shows a title instead of its arguments, for example "sshd: anna [priv]", is no command to repeat.
    const std::string& first = arguments.front();
    if (arguments.size() == 1 && first.find(": ") != std::string::npos) return first;
    std::string text;
    for (const std::string& argument : arguments) {
        if (!text.empty()) text += ' ';
        text += quoted_argument(argument);
    }
    return text;
}

}  // namespace model
