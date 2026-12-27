#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "hailstone/error.hpp"

namespace hailstone {

// Unsigned integer of any size. The value is kept in 64-bit words, least significant first, without
// leading zero words, so every value, zero included, has exactly one representation.
class Natural {
public:
    using Word = std::uint64_t;

    template <class Int>
    using IfInteger = std::enable_if_t<std::is_integral_v<Int> && !std::is_same_v<Int, bool>, int>;

    Natural() = default;

    // Implicit on purpose: `Natural n = 27;`. A negative argument throws ErrorKind::arithmetic.
    template <class Int, IfInteger<Int> = 0>
    Natural(Int value) {
        static_assert(sizeof(Int) <= sizeof(Word), "integers of up to 64 bits");
        if constexpr (std::is_signed_v<Int>) {
            if (value < 0) throw Error(ErrorKind::arithmetic, "a natural number cannot be negative");
        }
        if (value != 0) words_.push_back(static_cast<Word>(value));
    }

    // Plain digits only, at least one; leading zeros are fine. The full input syntax with signs, powers
    // and separators is in number_text.hpp.
    static Natural from_decimal(std::string_view digits);
    static Natural from_hex(std::string_view digits);
    static Natural from_words(std::vector<Word> least_significant_first);
    static Natural power(const Natural& base, std::uint64_t exponent);

    std::string to_decimal() const;
    std::string to_hex() const;  // lower case, without prefix

    bool is_zero() const noexcept { return words_.empty(); }
    bool is_one() const noexcept { return words_.size() == 1 && words_[0] == 1; }
    bool is_even() const noexcept { return words_.empty() || (words_[0] & 1) == 0; }
    std::uint64_t bit_length() const noexcept;       // 0 for zero
    std::uint64_t decimal_length() const;            // number of decimal digits, 1 for zero
    const std::vector<Word>& words() const noexcept { return words_; }
    std::optional<std::uint64_t> to_u64() const noexcept;  // empty when the value needs more than 64 bits

    // Negative, zero or positive, like memcmp.
    int compare(const Natural& other) const noexcept;
    template <class Int, IfInteger<Int> = 0>
    int compare(Int other) const noexcept {
        if constexpr (std::is_signed_v<Int>) {
            if (other < 0) return 1;
        }
        return compare_word(static_cast<Word>(other));
    }

    Natural& operator+=(const Natural& other);
    Natural& operator-=(const Natural& other);  // throws ErrorKind::arithmetic when the result would be negative
    Natural& multiply_by(Word factor);
    Natural& add_word(Word addend);
    Word divide_by(Word divisor);  // leaves the quotient, returns the remainder; throws on 0
    Natural& operator<<=(std::uint64_t bits);
    Natural& operator>>=(std::uint64_t bits);

    // *this = floor(source / 2^shift) * factor + addend in a single pass, shift < 64. `source` may be *this.
    // This is all the arithmetic that many Collatz steps at once need.
    void assign_shifted_product(const Natural& source, unsigned shift, Word factor, Word addend);

    friend Natural operator+(Natural a, const Natural& b) { return a += b; }
    friend Natural operator-(Natural a, const Natural& b) { return a -= b; }
    friend Natural operator*(const Natural& a, const Natural& b);
    friend Natural operator<<(Natural a, std::uint64_t bits) { return a <<= bits; }
    friend Natural operator>>(Natural a, std::uint64_t bits) { return a >>= bits; }

    friend bool operator==(const Natural& a, const Natural& b) noexcept { return a.words_ == b.words_; }
    friend bool operator!=(const Natural& a, const Natural& b) noexcept { return a.words_ != b.words_; }
    friend bool operator<(const Natural& a, const Natural& b) noexcept { return a.compare(b) < 0; }
    friend bool operator>(const Natural& a, const Natural& b) noexcept { return a.compare(b) > 0; }
    friend bool operator<=(const Natural& a, const Natural& b) noexcept { return a.compare(b) <= 0; }
    friend bool operator>=(const Natural& a, const Natural& b) noexcept { return a.compare(b) >= 0; }

    // Comparison with machine integers takes these overloads, which never convert a negative number.
    template <class Int, IfInteger<Int> = 0>
    friend bool operator==(const Natural& a, Int b) noexcept { return a.compare(b) == 0; }
    template <class Int, IfInteger<Int> = 0>
    friend bool operator!=(const Natural& a, Int b) noexcept { return a.compare(b) != 0; }
    template <class Int, IfInteger<Int> = 0>
    friend bool operator<(const Natural& a, Int b) noexcept { return a.compare(b) < 0; }
    template <class Int, IfInteger<Int> = 0>
    friend bool operator>(const Natural& a, Int b) noexcept { return a.compare(b) > 0; }
    template <class Int, IfInteger<Int> = 0>
    friend bool operator<=(const Natural& a, Int b) noexcept { return a.compare(b) <= 0; }
    template <class Int, IfInteger<Int> = 0>
    friend bool operator>=(const Natural& a, Int b) noexcept { return a.compare(b) >= 0; }

private:
    int compare_word(Word other) const noexcept;
    void trim() noexcept;

    std::vector<Word> words_;
};

}  // namespace hailstone
