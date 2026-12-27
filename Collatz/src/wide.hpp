#pragma once

#include <cstdint>

namespace hailstone::detail {

__extension__ typedef unsigned __int128 u128;

inline std::uint64_t high_word(u128 value) { return static_cast<std::uint64_t>(value >> 64); }
inline std::uint64_t low_word(u128 value) { return static_cast<std::uint64_t>(value); }

inline unsigned bit_length(std::uint64_t value) {
    return value == 0 ? 0U : 64U - static_cast<unsigned>(__builtin_clzll(value));
}

inline unsigned bit_length(u128 value) {
    return high_word(value) != 0 ? 64U + bit_length(high_word(value)) : bit_length(low_word(value));
}

// Division of a two-word number by a fixed one-word divisor with one multiplication by a precomputed
// reciprocal (N. Moeller, T. Granlund, "Improved division by invariant integers", 2011, algorithm 4).
class WordDivider {
public:
    explicit WordDivider(std::uint64_t divisor)
        : shift_(static_cast<unsigned>(__builtin_clzll(divisor))),
          divisor_(divisor << shift_),
          reciprocal_(low_word(~u128{0} / divisor_)) {}  // the subtracted 2^64 falls away in the low word

    unsigned shift() const { return shift_; }

    // Divides remainder * 2^64 + low. `remainder` must be below the shifted divisor and is replaced by the
    // new remainder. The caller shifts the dividend left by shift() and the last remainder back.
    std::uint64_t divide(std::uint64_t& remainder, std::uint64_t low) const {
        u128 quotient = u128{reciprocal_} * remainder;
        quotient += (u128{remainder} << 64) | low;
        std::uint64_t q = high_word(quotient) + 1;
        std::uint64_t r = low - q * divisor_;
        if (r > low_word(quotient)) {
            --q;
            r += divisor_;
        }
        if (r >= divisor_) {
            ++q;
            r -= divisor_;
        }
        remainder = r;
        return q;
    }

private:
    unsigned shift_;
    std::uint64_t divisor_;
    std::uint64_t reciprocal_;
};

// Bounds for the number of decimal digits of a value with `bits` bits (bits >= 1), from
// 0.30102999566 < log10(2) < 0.30102999567. They differ by at most one for every length that fits into memory.
inline std::uint64_t min_digits(std::uint64_t bits) {
    return low_word(u128{bits - 1} * 30102999566U / 100000000000U) + 1;
}
inline std::uint64_t max_digits(std::uint64_t bits) {
    return low_word(u128{bits} * 30102999567U / 100000000000U) + 1;
}

}  // namespace hailstone::detail
