#pragma once

#include <cstdint>

#include "hailstone/natural.hpp"

namespace hailstone {

// The generator behind random starts: SplitMix64 (Steele, Lea, Flood 2014). It is written out here, and described in
// the README, so that a seed means the same number everywhere.
class SeededGenerator {
public:
    explicit SeededGenerator(std::uint64_t seed) noexcept : state_(seed) {}

    std::uint64_t next() noexcept;

    // Uniform in 0 .. bound - 1. Draws that would favour small results are discarded. `bound` must not be 0.
    std::uint64_t below(std::uint64_t bound) noexcept;

private:
    std::uint64_t state_;
};

// A number with exactly `digits` decimal digits, all such numbers being equally likely as far as a 64-bit seed can
// select them. Throws Error when `digits` is 0.
Natural random_start(std::uint64_t digits, std::uint64_t seed);

// 64 bits from the random source of the operating system. Throws std::system_error when it is not available.
std::uint64_t system_seed();

}  // namespace hailstone
