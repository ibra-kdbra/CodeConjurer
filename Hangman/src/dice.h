// Random numbers that are the same on every computer for the same seed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <random>

namespace hangman {

// The standard fixes the numbers of std::mt19937_64, but not those of its distributions. That is why the step from
// the raw numbers to a range is made here.
class Dice {
public:
    explicit Dice(std::uint64_t seed) : engine_(seed) {}

    // An even choice from 0 to count - 1; count must not be 0.
    std::size_t below(std::size_t count);

    // A different value at every start of the program.
    static std::uint64_t freshSeed();

private:
    std::mt19937_64 engine_;
};

} // namespace hangman
