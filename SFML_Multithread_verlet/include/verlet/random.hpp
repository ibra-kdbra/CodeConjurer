#pragma once

#include <cstdint>

namespace verlet {

/// One round of SplitMix64 (Steele, Lea, Flood 2014): turns any number into a well mixed one.
constexpr std::uint64_t mix_bits(std::uint64_t value) {
    value += 0x9E3779B97F4A7C15u;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9u;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBu;
    return value ^ (value >> 31);
}

/// Random numbers that are the same on every system. The distributions of the C++ standard library are not:
/// each vendor may turn the same bits into different numbers.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint64_t bits() {
        const std::uint64_t result = mix_bits(state_);
        state_ += 0x9E3779B97F4A7C15u;
        return result;
    }

    /// 0 <= result < 1, in steps of 2^-53.
    double unit() { return static_cast<double>(bits() >> 11) * 0x1.0p-53; }

    /// low <= result <= high.
    double between(double low, double high) { return low + (high - low) * unit(); }

private:
    std::uint64_t state_;
};

}  // namespace verlet
