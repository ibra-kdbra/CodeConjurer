#include "hailstone/random_start.hpp"

#include <random>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/random.h>
#endif
#define HAILSTONE_HAS_GETENTROPY 1
#endif

namespace hailstone {

std::uint64_t SeededGenerator::next() noexcept {
    state_ += 0x9E3779B97F4A7C15U;
    std::uint64_t mixed = state_;
    mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9U;
    mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBU;
    return mixed ^ (mixed >> 31);
}

std::uint64_t SeededGenerator::below(std::uint64_t bound) noexcept {
    const std::uint64_t surplus = (UINT64_MAX % bound + 1) % bound;  // 2^64 mod bound
    std::uint64_t draw = next();
    while (draw > UINT64_MAX - surplus) draw = next();
    return draw % bound;
}

Natural random_start(std::uint64_t digits, std::uint64_t seed) {
    if (digits == 0) throw Error(ErrorKind::out_of_range, "a number has at least 1 digit");
    constexpr std::uint64_t group = 18;
    SeededGenerator generator(seed);
    const std::uint64_t leading = (digits - 1) % group + 1;
    std::uint64_t smallest = 1;
    for (std::uint64_t i = 1; i < leading; ++i) smallest *= 10;
    Natural value = smallest + generator.below(9 * smallest);
    for (std::uint64_t rest = digits - leading; rest > 0; rest -= group) {
        value.multiply_by(1'000'000'000'000'000'000U);
        value.add_word(generator.below(1'000'000'000'000'000'000U));
    }
    return value;
}

std::uint64_t system_seed() {
#ifdef HAILSTONE_HAS_GETENTROPY
    std::uint64_t seed = 0;
    if (getentropy(&seed, sizeof seed) == 0) return seed;
#endif
    std::random_device device;
    return (std::uint64_t{device()} << 32) | device();
}

}  // namespace hailstone
