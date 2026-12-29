#include "trig/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <locale>
#include <sstream>

namespace trig {

namespace {

constexpr std::size_t longestNumber = 100;

/// printf writes the decimal point of the language that the surrounding program has chosen. Whatever is no digit, sign or exponent is it.
std::string withPoint(const char* text) {
    std::string result;
    bool inPoint = false;
    for (; *text; ++text) {
        const char c = *text;
        const bool ordinary = (c >= '0' && c <= '9') || c == '-' || c == '+' || c == 'e';
        if (ordinary)
            result += c;
        else if (!inPoint)
            result += '.';
        inPoint = !ordinary;
    }
    return result;
}

}  // namespace

std::optional<double> parseDecimal(std::string_view text) {
    // The form is checked first, because the library would also take hexadecimal numbers, "inf" or white space.
    std::size_t i = 0;
    const auto digits = [&] {
        const std::size_t start = i;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
        return i - start;
    };
    if (text.empty() || text.size() > longestNumber) return std::nullopt;
    if (text[i] == '+' || text[i] == '-') ++i;
    std::size_t mantissa = digits();
    if (i < text.size() && text[i] == '.') {
        ++i;
        mantissa += digits();
    }
    if (mantissa == 0) return std::nullopt;
    if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
        ++i;
        if (i < text.size() && (text[i] == '+' || text[i] == '-')) ++i;
        if (digits() == 0) return std::nullopt;
    }
    if (i != text.size()) return std::nullopt;
    std::istringstream stream{std::string(text)};
    stream.imbue(std::locale::classic());
    double value = 0;
    if (!(stream >> value) || !std::isfinite(value)) return std::nullopt;
    return value;
}

std::optional<int> parseCount(std::string_view text) {
    if (text.empty() || text.size() > 9) return std::nullopt;
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return std::nullopt;
        value = value * 10 + (c - '0');
    }
    return value;
}

std::string formatNumber(double value, int digits) {
    char text[64];
    std::snprintf(text, sizeof text, "%.*g", std::clamp(digits, 1, 17), value == 0 ? 0.0 : value);
    return withPoint(text);
}

std::string formatFixed(double value, int decimals) {
    char text[400];
    std::snprintf(text, sizeof text, "%.*f", std::clamp(decimals, 0, 40), value);
    std::string result = withPoint(text);
    if (result.front() == '-' && result.find_first_not_of("-0.") == std::string::npos) result.erase(0, 1);
    return result;
}

std::string withMinusSign(std::string text) {
    for (std::size_t i = 0; (i = text.find('-', i)) != std::string::npos; i += 3) text.replace(i, 1, "\xe2\x88\x92");
    return text;
}

}  // namespace trig
