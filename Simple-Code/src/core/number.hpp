// Reading and writing 64 bit whole numbers, independent of the locale.
#pragma once

#include <charconv>
#include <cstdint>
#include <string>

namespace algo {

enum class NumberState { Good, NotANumber, OutOfRange };

inline NumberState parseNumber(const char* begin, const char* end, std::int64_t& result) {
    if (begin != end && *begin == '+') {
        ++begin;
        if (begin == end || *begin == '-') return NumberState::NotANumber;
    }
    const auto [rest, error] = std::from_chars(begin, end, result);
    if (error == std::errc::invalid_argument || rest != end) return NumberState::NotANumber;
    return error == std::errc() ? NumberState::Good : NumberState::OutOfRange;
}

inline NumberState parseNumber(const std::string& text, std::int64_t& result) {
    return parseNumber(text.data(), text.data() + text.size(), result);
}

} // namespace algo
