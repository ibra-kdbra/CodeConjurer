#include "dice.h"

#include <chrono>
#include <exception>

namespace hangman {

std::size_t Dice::below(std::size_t count) {
    const std::uint64_t range = count;
    // Values from the incomplete last block would make small results more likely.
    const std::uint64_t complete = std::mt19937_64::max() - std::mt19937_64::max() % range;
    std::uint64_t value = engine_();
    while (value >= complete) {
        value = engine_();
    }
    return static_cast<std::size_t>(value % range);
}

std::uint64_t Dice::freshSeed() {
    // The clock is mixed in because random_device may be missing, or may return a fixed sequence on some systems.
    auto seed = static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
    try {
        std::random_device device;
        seed ^= static_cast<std::uint64_t>(device()) << 32;
        seed ^= device();
    } catch (const std::exception&) {
    }
    return seed;
}

} // namespace hangman
