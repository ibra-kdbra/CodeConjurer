#include "term/terminal_type.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>

namespace term {
namespace {

constexpr std::size_t largest_entry = 32768;  // the limit of the format, see term(5)

std::optional<std::string> read_entry(const std::string& name, const std::vector<std::string>& directories) {
    char hexadecimal[8];
    std::snprintf(hexadecimal, sizeof hexadecimal, "%02x", static_cast<unsigned char>(name[0]));
    for (const std::string& directory : directories) {
        for (const std::string& group : {name.substr(0, 1), std::string(hexadecimal)}) {
            std::ifstream file(directory + "/" + group + "/" + name, std::ios::binary);
            if (!file) continue;
            std::string content(largest_entry, '\0');
            file.read(content.data(), static_cast<std::streamsize>(content.size()));
            content.resize(static_cast<std::size_t>(std::max<std::streamsize>(file.gcount(), 0)));
            if (!content.empty()) return content;
        }
    }
    return std::nullopt;
}

int number_of_colors(const std::string& entry) {
    const auto short_at = [&](std::size_t at) {
        if (at + 2 > entry.size()) return -1;
        const int value = static_cast<unsigned char>(entry[at]) | static_cast<unsigned char>(entry[at + 1]) << 8;
        return value > 32767 ? -1 : value;
    };
    // Header of six numbers, names, flags, a padding byte if the position is odd, then the numbers.
    const bool wide_numbers = short_at(0) == 01036;
    const int names = short_at(2);
    const int flags = short_at(4);
    const int numbers = short_at(6);
    constexpr int max_colors = 13;
    if (names < 0 || flags < 0 || numbers <= max_colors) return 0;
    std::size_t at = 12 + static_cast<std::size_t>(names) + static_cast<std::size_t>(flags);
    at += at % 2;
    if (!wide_numbers) return short_at(at + 2 * max_colors);
    const int low = short_at(at + 4 * max_colors);
    const int high = short_at(at + 4 * max_colors + 2);
    return high == 0 ? low : high > 0 ? 65536 : -1;
}

}  // namespace

TerminalType examine_terminal(const std::string& name, const std::vector<std::string>& directories) {
    TerminalType type;
    if (name.empty()) {
        type.problem = "the variable TERM is not set, so the kind of terminal is unknown";
        return type;
    }
    if (name.size() > 255 || name.find('/') != std::string::npos || name.find('\0') != std::string::npos) {
        type.problem = "the variable TERM does not contain the name of a terminal";
        return type;
    }

    if (const auto entry = read_entry(name, directories)) {
        if (entry->find("\x1b[%i%p1%d;%p2%dH") == std::string::npos) {
            type.problem = "the terminal \"" + name + "\" cannot place the cursor";
            return type;
        }
        const int colors = number_of_colors(*entry);
        type.usable = true;
        type.colors = colors >= 256 ? ColorDepth::extended : colors >= 8 ? ColorDepth::basic : ColorDepth::none;
        return type;
    }

    const auto begins_with = [&](std::string_view start) { return name.compare(0, start.size(), start) == 0; };
    for (const char* family : {"xterm", "screen", "tmux", "rxvt", "linux", "konsole", "gnome", "vte", "alacritty", "foot",
                               "kitty", "wezterm", "st-", "putty", "cygwin", "ansi"}) {
        if (!begins_with(family)) continue;
        type.usable = true;
        type.colors = name.find("256color") != std::string::npos ? ColorDepth::extended : ColorDepth::basic;
        return type;
    }
    if (begins_with("vt1") || begins_with("vt2")) {
        type.usable = true;
        return type;
    }
    type.problem = "the terminal \"" + name + "\" is unknown on this computer";
    return type;
}

std::vector<std::string> terminfo_directories() {
    std::vector<std::string> directories;
    if (const char* own = std::getenv("TERMINFO")) directories.emplace_back(own);
    if (const char* home = std::getenv("HOME")) directories.push_back(std::string(home) + "/.terminfo");
    if (const char* list = std::getenv("TERMINFO_DIRS")) {
        std::string directory;
        for (const char* at = list;; ++at) {
            if (*at && *at != ':') {
                directory += *at;
                continue;
            }
            if (!directory.empty()) directories.push_back(directory);
            directory.clear();
            if (!*at) break;
        }
    }
    for (const char* usual : {"/etc/terminfo", "/lib/terminfo", "/usr/share/terminfo", "/usr/lib/terminfo",
                              "/usr/local/share/terminfo"}) {
        directories.emplace_back(usual);
    }
    return directories;
}

}  // namespace term
