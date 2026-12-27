#pragma once

#include <cstdint>

namespace snake {

/// SplitMix64: a small generator that gives the same numbers on every computer, unlike the distributions of <random>.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ += 0x9E3779B97F4A7C15u;
        std::uint64_t mixed = state_;
        mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9u;
        mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBu;
        return mixed ^ (mixed >> 31);
    }

    /// 0 to limit-1, every number equally likely. The limit must not be 0.
    std::uint64_t below(std::uint64_t limit)
    {
        const std::uint64_t usable = UINT64_MAX - UINT64_MAX % limit;
        std::uint64_t number = next();
        while (number >= usable)
            number = next();
        return number % limit;
    }

private:
    std::uint64_t state_;
};

} // namespace snake
