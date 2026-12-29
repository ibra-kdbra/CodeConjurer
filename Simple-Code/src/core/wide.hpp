// Wide: a signed whole number with 128 bits.
//
// The inputs of the problems have 64 bits. A sum of a million of them does not
// fit into 64 bits any more, so every sum, distance and cost is a Wide. The type
// is built from two 64 bit halves because standard C++ has no 128 bit integer.
#pragma once

#include <cstdint>
#include <string>

namespace algo {

class Wide {
public:
    constexpr Wide() = default;
    constexpr Wide(std::int64_t value) // NOLINT: the conversion is wanted
        : high_(value < 0 ? ~std::uint64_t{0} : 0), low_(static_cast<std::uint64_t>(value)) {}

    static constexpr Wide fromHalves(std::uint64_t high, std::uint64_t low) {
        Wide result;
        result.high_ = high;
        result.low_ = low;
        return result;
    }

    constexpr bool isNegative() const { return (high_ >> 63) != 0; }
    constexpr bool isZero() const { return high_ == 0 && low_ == 0; }
    constexpr std::uint64_t lowHalf() const { return low_; }
    constexpr std::uint64_t highHalf() const { return high_; }

    constexpr bool fitsInt64() const { return high_ == ((low_ >> 63) != 0 ? ~std::uint64_t{0} : 0); }

    // Only meaningful if fitsInt64().
    constexpr std::int64_t toInt64() const {
        return low_ >> 63 ? -static_cast<std::int64_t>(~low_) - 1 : static_cast<std::int64_t>(low_);
    }

    constexpr Wide operator-() const {
        const std::uint64_t low = ~low_ + 1;
        return fromHalves(~high_ + (low == 0 ? 1 : 0), low);
    }
    constexpr Wide& operator+=(const Wide& other) {
        const std::uint64_t low = low_ + other.low_;
        high_ += other.high_ + (low < low_ ? 1 : 0);
        low_ = low;
        return *this;
    }
    constexpr Wide& operator-=(const Wide& other) {
        const std::uint64_t borrow = low_ < other.low_ ? 1 : 0;
        low_ -= other.low_;
        high_ -= other.high_ + borrow;
        return *this;
    }
    friend constexpr Wide operator+(Wide a, const Wide& b) { return a += b; }
    friend constexpr Wide operator-(Wide a, const Wide& b) { return a -= b; }

    friend constexpr bool operator==(const Wide& a, const Wide& b) {
        return a.high_ == b.high_ && a.low_ == b.low_;
    }
    friend constexpr bool operator!=(const Wide& a, const Wide& b) { return !(a == b); }
    friend constexpr bool operator<(const Wide& a, const Wide& b) {
        // Flipping the sign bit makes the order of the unsigned halves the signed order.
        const std::uint64_t flip = std::uint64_t{1} << 63;
        if (a.high_ != b.high_) return (a.high_ ^ flip) < (b.high_ ^ flip);
        return a.low_ < b.low_;
    }
    friend constexpr bool operator>(const Wide& a, const Wide& b) { return b < a; }
    friend constexpr bool operator<=(const Wide& a, const Wide& b) { return !(b < a); }
    friend constexpr bool operator>=(const Wide& a, const Wide& b) { return !(a < b); }

    // Divides a number that is not negative and returns the remainder.
    std::uint32_t divideBy(std::uint32_t divisor);

    std::string toString() const;

private:
    std::uint64_t high_ = 0;
    std::uint64_t low_ = 0;
};

} // namespace algo
