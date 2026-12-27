#include "numbers.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <locale>
#include <new>
#include <sstream>
#include <system_error>

namespace jsonconverter {

namespace {

// Whether a number that std::from_chars puts outside the range of double is too large; otherwise
// it is too small. One of the two is certain, so the place of the first digit that is not zero is
// enough to tell them apart.
bool is_too_large(std::string_view text) noexcept {
    constexpr std::int64_t huge = 100'000'000'000'000'000;  // far beyond any text, far from overflow
    std::int64_t magnitude = 0;  // power of ten of the first digit that is not zero, plus one
    bool in_fraction = false;
    bool significant = false;
    std::size_t place = 0;
    for (; place < text.size() && text[place] != 'e' && text[place] != 'E'; ++place) {
        const char character = text[place];
        if (character == '.') {
            in_fraction = true;
        } else if (character >= '0' && character <= '9') {
            significant = significant || character != '0';
            if (in_fraction && !significant) {
                --magnitude;
            } else if (!in_fraction && significant) {
                ++magnitude;
            }
        }
    }
    std::int64_t exponent = 0;
    bool negative = false;
    for (++place; place < text.size(); ++place) {
        if (text[place] == '-') {
            negative = true;
        } else if (text[place] != '+' && exponent < huge) {
            exponent = exponent * 10 + (text[place] - '0');
        }
    }
    return significant && magnitude + (negative ? -exponent : exponent) > 0;
}

// Reads a number so close to zero that std::from_chars calls it out of range.
double read_tiny(std::string_view text) {
    // Most libraries do that only for numbers that have to be rounded to zero.
    constexpr std::string_view smallest = "5e-324";
    double number = 0;
    if (std::from_chars(smallest.data(), smallest.data() + smallest.size(), number).ec == std::errc()) {
        return text.front() == '-' ? -0.0 : 0.0;
    }
    // The library of GCC 11 does it for all numbers below 2.3e-308. A stream with the classic locale
    // can read them. It is not the usual way because some systems switch the locale of the whole
    // program for it.
    std::istringstream stream{std::string(text)};
    stream.imbue(std::locale::classic());
    stream.exceptions(std::ios::badbit);  // otherwise the stream keeps std::bad_alloc to itself
    stream >> number;
    if (stream.fail()) {
        throw std::bad_alloc();  // the text is a number, so nothing else can be the reason
    }
    return number;
}

}  // namespace

bool is_number(std::string_view text) noexcept {
    const auto next_is = [&text](std::string_view characters) {
        return !text.empty() && characters.find(text.front()) != std::string_view::npos;
    };
    const auto skip_digits = [&] {
        const std::size_t before = text.size();
        while (next_is("0123456789")) {
            text.remove_prefix(1);
        }
        return text.size() < before;
    };

    if (next_is("-")) {
        text.remove_prefix(1);
    }
    if (next_is("0")) {
        text.remove_prefix(1);
    } else if (!skip_digits()) {
        return false;
    }
    if (next_is(".")) {
        text.remove_prefix(1);
        if (!skip_digits()) {
            return false;
        }
    }
    if (next_is("eE")) {
        text.remove_prefix(1);
        if (next_is("+-")) {
            text.remove_prefix(1);
        }
        if (!skip_digits()) {
            return false;
        }
    }
    return text.empty();
}

std::optional<double> to_double(std::string_view text) {
    // Unlike strtod, std::from_chars does not depend on the locale.
    double number = 0;
    const std::from_chars_result result = std::from_chars(text.data(), text.data() + text.size(), number);
    if (result.ec == std::errc::result_out_of_range) {
        if (is_too_large(text)) {
            return std::nullopt;
        }
        return read_tiny(text);
    }
    if (result.ec != std::errc()) {
        // Older libraries copy long numbers. The text is a number, so whatever they call it, all that
        // can be wrong with it is a lack of memory.
        throw std::bad_alloc();
    }
    if (std::isinf(number)) {
        return std::nullopt;
    }
    return number;
}

void append_double(std::string& text, double number) {
    // Plain notation for numbers of everyday size, the exponent for the others.
    const double magnitude = std::fabs(number);
    const bool plain = magnitude == 0 || (magnitude >= 1e-5 && magnitude < 1e16);
    char buffer[40];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, number,
                                                      plain ? std::chars_format::fixed : std::chars_format::scientific);
    const std::string_view digits(buffer, static_cast<std::size_t>(result.ptr - buffer));
    text += digits;
    if (plain && digits.find('.') == std::string_view::npos) {
        text += ".0";
    }
}

}  // namespace jsonconverter
