// Random numbers with a fixed start, the same on every system.
#pragma once

#include <cstdint>
#include <random>
#include <vector>

class Random {
public:
    explicit Random(std::uint64_t seed) : engine_(seed) {}
    // From low to high, both included.
    std::int64_t between(std::int64_t low, std::int64_t high) {
        const std::uint64_t range = static_cast<std::uint64_t>(high) - static_cast<std::uint64_t>(low) + 1;
        const std::uint64_t value = range == 0 ? engine_() : engine_() % range;
        return static_cast<std::int64_t>(static_cast<std::uint64_t>(low) + value);
    }
    int integer(int low, int high) { return static_cast<int>(between(low, high)); }
    std::size_t size(std::size_t low, std::size_t high) {
        return static_cast<std::size_t>(between(static_cast<std::int64_t>(low), static_cast<std::int64_t>(high)));
    }
    std::vector<std::int64_t> list(std::size_t size, std::int64_t low, std::int64_t high) {
        std::vector<std::int64_t> values(size);
        for (std::int64_t& value : values) value = between(low, high);
        return values;
    }

private:
    std::mt19937_64 engine_;
};
