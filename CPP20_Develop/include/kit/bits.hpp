// bit_set<Count>: a fixed number of bits.
#ifndef KIT_BITS_HPP
#define KIT_BITS_HPP

#include "check.hpp"
#include "forward.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace kit {

/// Count bits, all 0 at first. Compared with std::bitset it is usable in constant expressions, finds the next bit that is set,
/// counts the bits before a position, and is only as large as necessary (1 byte for up to 8 bits).
template <std::size_t Count> class bit_set {
    using word = std::conditional_t<(Count <= 8), std::uint8_t,
                                    std::conditional_t<(Count <= 16), std::uint16_t, std::conditional_t<(Count <= 32), std::uint32_t, std::uint64_t>>>;
    static constexpr std::size_t word_bits = sizeof(word) * 8;
    static constexpr std::size_t words = Count == 0 ? 1 : (Count + word_bits - 1) / word_bits;
    word word_[words] = {};

    static constexpr word mask(std::size_t position) noexcept { return static_cast<word>(word{1} << (position % word_bits)); }

public:
    /// The number of bits.
    static constexpr std::size_t size() noexcept { return Count; }

    /// Is this bit set? Contract, here and below: position < size().
    constexpr bool test(std::size_t position) const noexcept
    {
        KIT_EXPECT(position < Count, "the position is outside of the bit set");
        return (word_[position / word_bits] & mask(position)) != 0;
    }
    constexpr bool operator[](std::size_t position) const noexcept { return test(position); }
    constexpr void set(std::size_t position) noexcept
    {
        KIT_EXPECT(position < Count, "the position is outside of the bit set");
        word_[position / word_bits] = static_cast<word>(word_[position / word_bits] | mask(position));
    }
    constexpr void set(std::size_t position, bool value) noexcept { value ? set(position) : clear(position); }
    constexpr void clear(std::size_t position) noexcept
    {
        KIT_EXPECT(position < Count, "the position is outside of the bit set");
        word_[position / word_bits] = static_cast<word>(word_[position / word_bits] & ~mask(position));
    }
    /// Clears all bits.
    constexpr void clear() noexcept
    {
        for (word& each : word_)
            each = 0;
    }

    /// How many bits are set?
    constexpr std::size_t count() const noexcept
    {
        std::size_t sum = 0;
        for (word each : word_)
            sum += static_cast<std::size_t>(std::popcount(each));
        return sum;
    }
    /// How many bits are set at the positions 0 to position - 1? Contract: position <= size().
    constexpr std::size_t count_before(std::size_t position) const noexcept
    {
        KIT_EXPECT(position <= Count, "the position is outside of the bit set");
        std::size_t sum = 0;
        for (std::size_t i = 0; i < position / word_bits; ++i)
            sum += static_cast<std::size_t>(std::popcount(word_[i]));
        if (position % word_bits)
            sum += static_cast<std::size_t>(std::popcount(static_cast<word>(word_[position / word_bits] & static_cast<word>(mask(position) - 1))));
        return sum;
    }
    constexpr bool any() const noexcept { return next(0) != Count; }
    constexpr bool none() const noexcept { return !any(); }
    constexpr bool all() const noexcept { return count() == Count; }

    /// The first position from `start` on whose bit is set, or size() if there is none.
    constexpr std::size_t next(std::size_t start) const noexcept
    {
        if (start >= Count)
            return Count;
        std::size_t index = start / word_bits;
        word rest = static_cast<word>(word_[index] & static_cast<word>(~static_cast<word>(mask(start) - 1)));
        while (rest == 0) {
            if (++index == words)
                return Count;
            rest = word_[index];
        }
        return index * word_bits + static_cast<std::size_t>(std::countr_zero(rest));
    }

    /// Bits that are set in one of both, in both, in exactly one, and in the first but not in the second.
    constexpr bit_set& operator|=(const bit_set& other) noexcept
    {
        for (std::size_t i = 0; i < words; ++i)
            word_[i] = static_cast<word>(word_[i] | other.word_[i]);
        return *this;
    }
    constexpr bit_set& operator&=(const bit_set& other) noexcept
    {
        for (std::size_t i = 0; i < words; ++i)
            word_[i] = static_cast<word>(word_[i] & other.word_[i]);
        return *this;
    }
    constexpr bit_set& operator^=(const bit_set& other) noexcept
    {
        for (std::size_t i = 0; i < words; ++i)
            word_[i] = static_cast<word>(word_[i] ^ other.word_[i]);
        return *this;
    }
    constexpr bit_set& operator-=(const bit_set& other) noexcept
    {
        for (std::size_t i = 0; i < words; ++i)
            word_[i] = static_cast<word>(word_[i] & ~other.word_[i]);
        return *this;
    }
    friend constexpr bit_set operator|(bit_set a, const bit_set& b) noexcept { return a |= b; }
    friend constexpr bit_set operator&(bit_set a, const bit_set& b) noexcept { return a &= b; }
    friend constexpr bit_set operator^(bit_set a, const bit_set& b) noexcept { return a ^= b; }
    friend constexpr bit_set operator-(bit_set a, const bit_set& b) noexcept { return a -= b; }
    friend constexpr bool operator==(const bit_set&, const bit_set&) = default;
};

} // namespace kit

#endif
