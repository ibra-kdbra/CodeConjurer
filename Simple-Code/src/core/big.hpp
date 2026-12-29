// Big: a whole number without upper limit.
//
// The digits are kept in groups of nine, lowest group first. This makes reading
// and printing trivial, which is what the problems with large results do most.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace algo {

class Big {
public:
    Big() = default;
    Big(std::int64_t value); // NOLINT: the conversion is wanted

    // text: an optional sign and at least one digit; false if it is anything else.
    static bool parse(const std::string& text, Big& result);

    // From 64 bit groups, lowest first.
    static Big fromBinary(std::vector<std::uint64_t> groups);

    bool isZero() const { return groups_.empty(); }
    bool isNegative() const { return negative_; }
    bool isOdd() const { return !groups_.empty() && groups_[0] % 2 != 0; }
    // Remainder by 4 of the amount without its sign (10^9 is a multiple of 4).
    unsigned modulo4() const { return groups_.empty() ? 0 : groups_[0] % 4; }
    std::size_t groupCount() const { return groups_.size(); }

    Big operator-() const;
    Big& operator+=(const Big& other);
    Big& operator-=(const Big& other);
    friend Big operator+(Big a, const Big& b) { return a += b; }
    friend Big operator-(Big a, const Big& b) { return a -= b; }

    // Factor and divisor may have up to 32 bits.
    Big& multiplyBy(std::uint32_t factor);
    std::uint32_t divideBy(std::uint32_t divisor);

    int compare(const Big& other) const;
    friend bool operator==(const Big& a, const Big& b) { return a.compare(b) == 0; }
    friend bool operator!=(const Big& a, const Big& b) { return a.compare(b) != 0; }
    friend bool operator<(const Big& a, const Big& b) { return a.compare(b) < 0; }

    std::string toString() const;

private:
    static constexpr std::uint32_t kBase = 1000000000;

    static int compareAmounts(const Big& a, const Big& b);
    void addAmount(const Big& other);
    void subtractSmallerAmount(const Big& other);
    void trim();

    std::vector<std::uint32_t> groups_;
    bool negative_ = false;
};

} // namespace algo
