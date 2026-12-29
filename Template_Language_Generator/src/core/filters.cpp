#include "core/filters.hpp"

#include <algorithm>

#include "core/text.hpp"

namespace cgen {

namespace {

bool is_punctuation(char c) {
    return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') || (c >= '[' && c <= '`') ||
           (c >= '{' && c <= '~');
}

bool is_word(char c) { return is_letter(c) || is_digit(c); }

std::string raw_text(std::string_view text) { return std::string(text); }

// "&amp;" or "&#38;" at the beginning of the text.
bool begins_with_entity(std::string_view text) {
    const auto end =
        std::find_if_not(text.begin() + 1, text.end(), [](char c) { return is_word(c) || c == '#'; });
    return end != text.end() && *end == ';' && end != text.begin() + 1;
}

// The length of a web address at this place that GitHub shows as a link although nothing marks
// it as one; 0 if there is none.
std::size_t web_address_length(std::string_view text, std::size_t begin) {
    const std::string start = to_lower(text.substr(begin, 8));
    const char previous = begin > 0 ? text[begin - 1] : ' ';
    const auto starts_with = [&](std::string_view word) { return start.compare(0, word.size(), word) == 0; };
    const bool has_scheme = starts_with("http://") || starts_with("https://") || starts_with("ftp://");
    const bool has_host = starts_with("www.") && std::string_view(" (*_~").find(previous) != std::string_view::npos;
    if (!(has_scheme && !is_letter(previous)) && !has_host) {
        return 0;
    }
    std::string_view address = text.substr(begin);
    address = address.substr(0, address.find_first_of(" <>"));
    // Punctuation at the end belongs to the sentence, and so does a bracket that is not opened.
    for (;;) {
        const char last = address.back();
        const bool open_bracket = last == ')' && std::count(address.begin(), address.end(), ')') >
                                                     std::count(address.begin(), address.end(), '(');
        if (!open_bracket && std::string_view("?!.,:;*_~'\"").find(last) == std::string_view::npos) {
            return address.size();
        }
        address.remove_suffix(1);
    }
}

}  // namespace

// Characters are escaped only where they would have a meaning, so that the file itself stays
// readable too: C:\data needs nothing, \* needs two backslashes more.
std::string markdown_text(std::string_view text) {
    const bool several_dollars = std::count(text.begin(), text.end(), '$') > 1;  // $...$ is a formula
    const std::size_t number_end =
        static_cast<std::size_t>(std::find_if_not(text.begin(), text.end(), is_digit) - text.begin());

    const auto has_meaning = [&](std::size_t i) {
        const char previous = i > 0 ? text[i - 1] : ' ';
        const char next = i + 1 < text.size() ? text[i + 1] : ' ';
        switch (text[i]) {
            case '\\':
                return i + 1 == text.size() || is_punctuation(next);
            case '`':
            case '*':
            case '[':
            case ']':
            case '~':
            case '|':
                return true;
            case '_':
                return !(is_word(previous) && is_word(next));
            case '<':
                return next != ' ';
            case '&':
                return begins_with_entity(text.substr(i));
            case '#':
                return previous == ' ';
            case '$':
                return several_dollars;
            case '>':
            case '+':
            case '-':
            case '=':
                return i == 0;
            case '.':
            case ')':
                return i > 0 && i == number_end;  // "1. " begins a list
            default:
                return false;
        }
    };
    const auto append_escaped = [&](std::string& result, std::size_t i) {
        if (has_meaning(i)) {
            result += '\\';
        }
        result += text[i];
    };
    // In a web address, or directly behind it, a backslash would become a part of the link, so
    // the address is marked as a link then: <https://example.org/~jane>.
    const auto marked_address_length = [&](std::size_t begin) -> std::size_t {
        const std::size_t length = web_address_length(text, begin);
        if (length == 0) {
            return 0;
        }
        const std::size_t last = std::min(text.find_first_of(" <", begin), text.size() - 1);
        for (std::size_t i = begin; i <= last; ++i) {
            if (has_meaning(i)) {
                return length;
            }
        }
        return 0;
    };

    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const std::size_t length = marked_address_length(i);
        if (length == 0) {
            if (text[i] == '\\' && !has_meaning(i) && marked_address_length(i + 1) > 0) {
                result += '\\';  // it would escape the mark
            }
            append_escaped(result, i);
            continue;
        }
        const bool has_scheme = text[i] != 'w' && text[i] != 'W';
        std::string address;
        std::string shown;
        for (const std::size_t end = i + length; i < end; ++i) {
            if (text[i] == '&' && begins_with_entity(text.substr(i))) {
                address += "&amp;";
            } else if (text[i] == '\\' && !has_scheme) {
                address += "\\\\";
            } else {
                address += text[i];
            }
            append_escaped(shown, i);
        }
        --i;
        result += has_scheme ? "<" + address + ">" : "[" + shown + "](<http://" + address + ">)";
    }
    return result;
}

std::string c_string_text(std::string_view text) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        // "??/" is a trigraph for a backslash in the older standards.
        if (c == '\\' || c == '"' || (c == '?' && i > 0 && text[i - 1] == '?')) {
            result += '\\';
        }
        result += c;
    }
    return result;
}

std::string c_comment_text(std::string_view text) {
    std::string result;
    for (const char c : text) {
        const char previous = result.empty() ? ' ' : result.back();
        const bool begin_or_end = (previous == '*' && c == '/') || (previous == '/' && c == '*');
        const bool trigraph = c == '/' && result.size() > 1 && result.compare(result.size() - 2, 2, "??") == 0;
        if (begin_or_end || trigraph) {
            result += ' ';
        }
        result += c;
    }
    if (!result.empty() && result.back() == '\\') {
        result += '.';  // otherwise the next line would belong to the comment
    }
    return result;
}

std::string make_text(std::string_view text) {
    std::string result;
    std::size_t backslashes = 0;  // directly before the current character
    for (const char c : text) {
        if (c == '#') {
            result.append(backslashes + 1, '\\');
        } else if (c == '$') {
            result += '$';
        }
        result += c;
        backslashes = c == '\\' ? backslashes + 1 : 0;
    }
    if (backslashes > 0) {
        result += "$()";  // an empty value; otherwise the next line would belong to this one
    }
    return result;
}

std::string cmake_text(std::string_view text) {
    std::string result;
    for (const char c : text) {
        if (c == '\\' || c == '"' || c == '$') {
            result += '\\';
        }
        result += c;
    }
    return result;
}

std::string pkgconfig_text(std::string_view text) {
    std::string result;
    for (const char c : text) {
        if (c == '#') {
            // There is no way to write a backslash directly before this character.
            result += !result.empty() && result.back() == '\\' ? " \\" : "\\";
        } else if (c == '$') {
            // pkg-config and pkgconf have no common way to write "${" as text.
            result += "${dollar}";
            continue;
        }
        result += c;
    }
    if (!result.empty() && result.back() == '\\') {
        result += '.';  // otherwise the next line would belong to this one
    }
    return result;
}

Filter find_filter(std::string_view name) {
    struct Entry {
        std::string_view name;
        Filter filter;
    };
    static constexpr Entry entries[] = {
        {"markdown", markdown_text}, {"c_string", c_string_text}, {"c_comment", c_comment_text},
        {"make", make_text},         {"cmake", cmake_text},       {"pkgconfig", pkgconfig_text},
        {"raw", raw_text},
    };
    for (const Entry& entry : entries) {
        if (entry.name == name) {
            return entry.filter;
        }
    }
    return nullptr;
}

}  // namespace cgen
