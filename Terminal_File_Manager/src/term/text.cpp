#include "term/text.hpp"

#include <langinfo.h>
#include <locale.h>
#include <wctype.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <vector>

namespace term {
namespace {

constexpr char32_t replacement = 0xFFFD;
constexpr int most_marks_per_letter = 8;

locale_t utf8_locale() {
    static const locale_t found = [] {
        for (const char* name : {"C.UTF-8", "C.utf8", "en_US.UTF-8"}) {
            if (const locale_t candidate = newlocale(LC_CTYPE_MASK, name, nullptr)) return candidate;
        }
        return locale_t{};
    }();
    return found;
}

// The width of a character is asked from the C library once and kept: wcwidth() depends on the locale of the thread,
// and the program has to know the width of a letter in every locale.
const std::vector<signed char>& width_table() {
    static const std::vector<signed char> table = [] {
        std::vector<signed char> widths(0x40000, 1);
        const locale_t locale = utf8_locale();
        if (!locale) return widths;
        const locale_t before = uselocale(locale);
        for (std::size_t value = 0; value < widths.size(); ++value) {
            widths[value] = static_cast<signed char>(wcwidth(static_cast<wchar_t>(value)));
        }
        uselocale(before);
        return widths;
    }();
    return table;
}

int table_width(char32_t value) {
    const auto& table = width_table();
    if (value < table.size()) return table[value];
    return value >= 0xE0100 && value <= 0xE01EF ? 0 : 1;  // variation selectors, private use
}

// Characters that would change the order of the text on the screen or that nobody could see.
bool must_be_spelled_out(char32_t value) {
    return (value >= 0x80 && value < 0xA0) || value == 0xAD || value == 0x061C || value == 0x180E || value == 0x200B ||
           value == 0x200E || value == 0x200F || (value >= 0x2028 && value <= 0x202E) ||
           (value >= 0x2060 && value <= 0x206F) || value == 0xFEFF || (value >= 0xFFF9 && value <= 0xFFFB) ||
           (value >= 0xE0000 && value <= 0xE007F);
}

std::string spelled_out(char32_t value) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "<U+%04X>", static_cast<unsigned>(value));
    return buffer;
}

bool is_mark(const CodePoint& point) {
    return point.valid && point.value >= 0x300 && !must_be_spelled_out(point.value) && table_width(point.value) == 0;
}

std::string spaces(int count) { return std::string(static_cast<std::size_t>(std::max(count, 0)), ' '); }

}  // namespace

CodePoint decode(std::string_view bytes, std::size_t at) {
    const auto byte = [&](std::size_t index) { return static_cast<unsigned char>(bytes[index]); };
    const unsigned char first = byte(at);
    if (first < 0x80) return {first, 1, true};

    const std::size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : 2;
    const CodePoint broken{replacement, 1, false};
    if (first < 0xC2 || first > 0xF4 || at + length > bytes.size()) return broken;

    char32_t value = first & (0x7F >> length);
    for (std::size_t index = 1; index < length; ++index) {
        if ((byte(at + index) & 0xC0) != 0x80) return broken;
        value = (value << 6) | (byte(at + index) & 0x3F);
    }
    const bool too_long = (length == 3 && value < 0x800) || (length == 4 && value < 0x10000);
    const bool surrogate = value >= 0xD800 && value <= 0xDFFF;
    if (too_long || surrogate || value > 0x10FFFF) return broken;
    return {value, length, true};
}

void append_utf8(std::string& out, char32_t value) {
    if (value < 0x80) {
        out += static_cast<char>(value);
    } else if (value < 0x800) {
        out += static_cast<char>(0xC0 | (value >> 6));
        out += static_cast<char>(0x80 | (value & 0x3F));
    } else if (value < 0x10000) {
        out += static_cast<char>(0xE0 | (value >> 12));
        out += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (value & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (value >> 18));
        out += static_cast<char>(0x80 | ((value >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (value & 0x3F));
    }
}

bool is_valid_utf8(std::string_view bytes) {
    for (std::size_t at = 0; at < bytes.size();) {
        const CodePoint point = decode(bytes, at);
        if (!point.valid) return false;
        at += point.length;
    }
    return true;
}

std::optional<Unit> UnitReader::next() {
    if (at_ >= bytes_.size()) return std::nullopt;

    Unit unit;
    unit.begin = at_;
    const CodePoint point = decode(bytes_, at_);
    bool takes_marks = true;
    if (is_mark(point)) {
        append_utf8(unit.shown, 0x25CC);  // a mark without a letter gets the usual dotted circle
        unit.width = 1;
    } else {
        at_ += point.length;
        if (!point.valid) {
            append_utf8(unit.shown, replacement);
            unit.width = 1;
        } else if (point.value < 0x20 || point.value == 0x7F) {
            append_utf8(unit.shown, point.value == 0x7F ? 0x2421 : 0x2400 + point.value);
            unit.width = 1;
        } else if (must_be_spelled_out(point.value) || table_width(point.value) < 0) {
            unit.shown = spelled_out(point.value);
            unit.width = static_cast<int>(unit.shown.size());
            takes_marks = false;
        } else {
            unit.shown.assign(bytes_.substr(unit.begin, point.length));
            unit.width = std::max(table_width(point.value), 1);
        }
    }

    // Marks beyond a reasonable number are taken along but not shown; they would only cover the lines above.
    for (int marks = 0; takes_marks && at_ < bytes_.size(); ++marks) {
        const CodePoint mark = decode(bytes_, at_);
        if (!is_mark(mark)) break;
        // U+FE0F asks for a coloured form. Some terminals make it wider, and the next character would then erase it.
        if (marks < most_marks_per_letter && mark.value != 0xFE0F) unit.shown.append(bytes_.substr(at_, mark.length));
        at_ += mark.length;
    }
    unit.end = at_;
    return unit;
}

std::string visible(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size());
    UnitReader reader(bytes);
    while (const auto unit = reader.next()) out += unit->shown;
    return out;
}

int width_of(std::string_view bytes) {
    int width = 0;
    UnitReader reader(bytes);
    while (const auto unit = reader.next()) width += unit->width;
    return width;
}

std::string clip(std::string_view bytes, int columns) {
    std::string out;
    int used = 0;
    UnitReader reader(bytes);
    while (const auto unit = reader.next()) {
        if (used + unit->width > columns) break;
        used += unit->width;
        out += unit->shown;
    }
    return out;
}

std::string shorten(std::string_view bytes, int columns, std::string_view mark) {
    if (columns <= 0) return {};
    const int mark_width = width_of(mark);
    std::string out;        // everything so far
    std::string with_mark;  // the longest beginning that leaves space for the mark
    int used = 0;
    UnitReader reader(bytes);
    while (const auto unit = reader.next()) {
        if (used + unit->width > columns) return with_mark + clip(mark, columns);
        used += unit->width;
        out += unit->shown;
        if (used + mark_width <= columns) with_mark = out;
    }
    return out;
}

std::string shorten_name(std::string_view name, int columns, std::string_view mark) {
    // Only a short ending is worth keeping, and a dot at the start does not begin one.
    constexpr int longest_ending = 8;
    const std::size_t dot = name.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 == name.size()) return shorten(name, columns, mark);
    const std::string_view ending = name.substr(dot);
    const int ending_width = width_of(ending);
    const int left = columns - ending_width - width_of(mark);
    if (ending_width > longest_ending || left < 1 || width_of(name) <= columns) return shorten(name, columns, mark);
    return clip(name.substr(0, dot), left) + std::string(mark) + visible(ending);
}

std::string pad_right(std::string_view bytes, int columns) {
    return visible(bytes) + spaces(columns - width_of(bytes));
}

std::string pad_left(std::string_view bytes, int columns) {
    return spaces(columns - width_of(bytes)) + visible(bytes);
}

std::string to_ascii(std::string_view bytes) {
    std::string out;
    UnitReader reader(bytes);
    while (const auto unit = reader.next()) {
        const bool plain = std::all_of(unit->shown.begin(), unit->shown.end(),
                                       [](char c) { return static_cast<unsigned char>(c) < 0x80; });
        out += plain ? unit->shown : std::string(static_cast<std::size_t>(unit->width), '?');
    }
    return out;
}

std::string fold_case(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size());
    for (std::size_t at = 0; at < bytes.size();) {
        const CodePoint point = decode(bytes, at);
        if (!point.valid) {
            out += bytes[at];
        } else if (point.value < 0x80) {
            const char c = static_cast<char>(point.value);
            out += c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
        } else {
            const locale_t locale = utf8_locale();
            const auto value = static_cast<wint_t>(point.value);
            append_utf8(out, static_cast<char32_t>(locale ? towlower_l(value, locale) : value));
        }
        at += point.length;
    }
    return out;
}

bool contains_ignoring_case(std::string_view text, std::string_view part) {
    return part.empty() || fold_case(text).find(fold_case(part)) != std::string::npos;
}

bool locale_is_utf8() {
    if (const locale_t locale = newlocale(LC_CTYPE_MASK, "", nullptr)) {
        const std::string codeset = nl_langinfo_l(CODESET, locale);
        freelocale(locale);
        return fold_case(codeset) == "utf-8" || fold_case(codeset) == "utf8";
    }
    // The name comes from the computer the user sits at, and only the terminal there decides what can be shown.
    for (const char* variable : {"LC_ALL", "LC_CTYPE", "LANG"}) {
        const char* value = std::getenv(variable);
        if (!value || !*value) continue;
        const std::string name = fold_case(value);
        return name.find("utf-8") != std::string::npos || name.find("utf8") != std::string::npos;
    }
    return false;
}

}  // namespace term
