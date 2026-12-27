#pragma once

#include <cstdint>

namespace ai2048 {

/// SplitMix64: small, fast, and the same numbers on every computer, unlike the distributions of <random>.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ += 0x9E3779B97F4A7C15u;
        return mix(state_);
    }

    /// 0 to limit-1, every number equally likely. The limit must be 1 to 2^32. The usual remainder would need a slow
    /// division for every number; this multiplication only needs one in very rare cases.
    std::uint32_t below(std::uint32_t limit)
    {
        std::uint64_t product = (next() >> 32) * limit;
        if (static_cast<std::uint32_t>(product) < limit) {
            const std::uint32_t uneven = (0u - limit) % limit;
            while (static_cast<std::uint32_t>(product) < uneven)
                product = (next() >> 32) * limit;
        }
        return static_cast<std::uint32_t>(product >> 32);
    }

    static std::uint64_t mix(std::uint64_t number)
    {
        number = (number ^ (number >> 30)) * 0xBF58476D1CE4E5B9u;
        number = (number ^ (number >> 27)) * 0x94D049BB133111EBu;
        return number ^ (number >> 31);
    }

    /// A seed that depends on both numbers, for example on the seed of a tournament and the number of a game.
    static std::uint64_t combine(std::uint64_t a, std::uint64_t b) { return mix(mix(a + 0x9E3779B97F4A7C15u) + b); }

private:
    std::uint64_t state_;
};

} // namespace ai2048
