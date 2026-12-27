#include "nodewise/quantity.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>

#include "nodewise/error.hpp"
#include "text.hpp"

namespace nodewise {

using detail::is_digit;
using detail::lower;
using detail::quote;

namespace {

struct Prefix {
    std::string_view text;  // lower case
    int exponent;
};
// The micro sign exists twice in Unicode: U+00B5 and the Greek letter U+03BC.
constexpr std::array<Prefix, 11> prefixes = {{{"meg", 6},
                                              {"t", 12},
                                              {"g", 9},
                                              {"k", 3},
                                              {"m", -3},
                                              {"u", -6},
                                              {"\xc2\xb5", -6},
                                              {"\xce\xbc", -6},
                                              {"n", -9},
                                              {"p", -12},
                                              {"f", -15}}};
constexpr std::array<std::string_view, 10> unit_words = {"ohm", "ohms", "v", "a", "f", "h", "hz", "s", "w", "deg"};

bool is_unit(std::string_view text) {
    return text.empty() || std::find(unit_words.begin(), unit_words.end(), text) != unit_words.end();
}

// The power of ten that the letters after a number stand for.
std::optional<int> suffix_exponent(std::string_view letters) {
    for (const Prefix& prefix : prefixes) {
        if (letters.substr(0, prefix.text.size()) == prefix.text && is_unit(letters.substr(prefix.text.size())))
            return prefix.exponent;
    }
    return is_unit(letters) ? std::optional<int>(0) : std::nullopt;
}

[[noreturn]] void refuse(ErrorKind kind, std::string_view word, const std::string& reason) {
    throw Error(kind, quote(word) + " " + reason, {std::string(word.substr(0, 200))});
}

}  // namespace

ReadNumber read_number(std::string_view word) {
    if (word.empty()) throw Error(ErrorKind::syntax, "a number is missing");
    std::size_t at = 0;
    const auto peek = [&](std::size_t offset) { return at + offset < word.size() ? word[at + offset] : '\0'; };

    // Rewritten without the suffix, so that std::from_chars rounds only once: 4.7k is read as 4.7e3.
    std::string plain;
    if (peek(0) == '+' || peek(0) == '-') {
        if (peek(0) == '-') plain += '-';
        ++at;
    }
    bool any_digit = false;
    bool all_zero = true;
    long long magnitude = 0;  // decimal position of the first digit that is not 0
    bool after_point = false;
    for (;; ++at) {
        const char c = peek(0);
        if (c == '.' && !after_point) {
            after_point = true;
        } else if (is_digit(c)) {
            any_digit = true;
            if (c != '0') all_zero = false;
            if (!after_point && !all_zero) ++magnitude;
            if (after_point && all_zero) --magnitude;
        } else {
            break;
        }
        plain += c;
    }
    if (!any_digit) refuse(ErrorKind::syntax, word, "is not a number");

    long long exponent = 0;
    const std::size_t sign = peek(1) == '+' || peek(1) == '-' ? 1 : 0;
    if (lower(peek(0)) == 'e' && is_digit(peek(1 + sign))) {
        const bool negative = peek(1) == '-';
        at += 1 + sign;
        for (; is_digit(peek(0)); ++at) {
            if (exponent < 100'000'000) exponent = exponent * 10 + (peek(0) - '0');
        }
        if (negative) exponent = -exponent;
    }

    const std::string_view letters = word.substr(at);
    std::string folded(letters);
    std::transform(folded.begin(), folded.end(), folded.begin(), lower);
    const std::optional<int> suffix = suffix_exponent(folded);
    if (!suffix) {
        const std::string_view rest = letters.substr(0, 200);
        if (rest.find_first_of(".0123456789") != std::string_view::npos)
            refuse(ErrorKind::syntax, word, "is not a number");
        refuse(ErrorKind::syntax, word, "is not a number: " + quote(rest) + " is not a known unit");
    }
    exponent += *suffix;

    ReadNumber result;
    result.capital_mega = *suffix == -3 && letters[0] == 'M';
    result.bare_farad = letters == "F";
    if (all_zero) return result;
    plain += "e" + std::to_string(exponent);
    const std::from_chars_result read = std::from_chars(plain.data(), plain.data() + plain.size(), result.value);
    if (read.ec != std::errc() || !std::isfinite(result.value) || result.value == 0) {
        if (magnitude + exponent > 0) refuse(ErrorKind::invalid_value, word, "is too large");
        refuse(ErrorKind::invalid_value, word, "is too small to be told from 0");
    }
    return result;
}

std::string write_number(double value) {
    std::array<char, 40> text{};
    const std::to_chars_result end = std::to_chars(text.data(), text.data() + text.size(), value + 0.0);
    return {text.data(), end.ptr};
}

std::string format_plain(double value, int digits) {
    std::array<char, 64> text{};
    const std::to_chars_result end = std::to_chars(text.data(), text.data() + text.size(), value + 0.0,
                                                   std::chars_format::general, std::clamp(digits, 1, 17));
    return {text.data(), end.ptr};
}

std::string format_engineering(double value, std::string_view unit, int digits) {
    const auto with_unit = [&](std::string number, std::string_view prefix) {
        if (!unit.empty() || !prefix.empty()) number += ' ';
        return number.append(prefix).append(unit);
    };
    if (value == 0) return with_unit("0", "");
    if (!std::isfinite(value)) return with_unit(format_plain(value, digits), "");

    // Scientific notation first: the prefix then follows from the rounded number, and 999.9999 mA becomes 1 A.
    digits = std::clamp(digits, 1, 17);
    std::array<char, 64> buffer{};
    const std::to_chars_result end = std::to_chars(buffer.data(), buffer.data() + buffer.size(), std::fabs(value),
                                                   std::chars_format::scientific, digits - 1);
    const std::string_view scientific(buffer.data(), static_cast<std::size_t>(end.ptr - buffer.data()));
    const std::size_t mark = scientific.find('e');
    int exponent = 0;
    const std::size_t first = mark + (scientific[mark + 1] == '+' ? 2 : 1);
    std::from_chars(scientific.data() + first, scientific.data() + scientific.size(), exponent);
    if (exponent < -15 || exponent > 14) return with_unit(format_plain(value, digits), "");

    const int step = (exponent + 15) / 3;
    constexpr std::array<std::string_view, 10> names = {"f", "p", "n", "u", "m", "", "k", "M", "G", "T"};
    const auto before_point = static_cast<std::size_t>(exponent + 15 - 3 * step + 1);
    std::string number;
    for (const char c : scientific.substr(0, mark)) {
        if (c != '.') number += c;
    }
    if (number.size() < before_point) number.append(before_point - number.size(), '0');
    if (number.size() > before_point) {
        number.insert(before_point, 1, '.');
        number.erase(number.find_last_not_of('0') + 1);
        if (number.back() == '.') number.pop_back();
    }
    if (value < 0) number.insert(0, 1, '-');
    return with_unit(std::move(number), names[static_cast<std::size_t>(step)]);
}

}  // namespace nodewise
