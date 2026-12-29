#include "core/wide.hpp"

#include <algorithm>

namespace algo {

std::uint32_t Wide::divideBy(std::uint32_t divisor) {
    // Long division, 32 bits at a time from the top.
    std::uint64_t rest = 0;
    const auto step = [&](std::uint64_t part) {
        const std::uint64_t current = (rest << 32) | part;
        rest = current % divisor;
        return current / divisor;
    };
    const std::uint64_t mask = 0xFFFFFFFFu;
    const std::uint64_t a = step(high_ >> 32);
    const std::uint64_t b = step(high_ & mask);
    const std::uint64_t c = step(low_ >> 32);
    const std::uint64_t d = step(low_ & mask);
    high_ = (a << 32) | b;
    low_ = (c << 32) | d;
    return static_cast<std::uint32_t>(rest);
}

std::string Wide::toString() const {
    if (fitsInt64()) return std::to_string(toInt64());
    const bool negative = isNegative();
    Wide rest = negative ? -*this : *this;
    std::string digits;
    while (!rest.isZero()) digits += static_cast<char>('0' + rest.divideBy(10));
    if (negative) digits += '-';
    std::reverse(digits.begin(), digits.end());
    return digits;
}

} // namespace algo
