#include "kfs/random.hpp"

#include <cmath>

namespace kfs {
namespace {

constexpr std::uint64_t golden_step = 0x9E3779B97F4A7C15u;

std::uint64_t mixed(std::uint64_t value) {
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9u;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBu;
    return value ^ (value >> 31);
}

}  // namespace

// Mixing twice puts the streams of one seed, and the same stream of neighbouring seeds, at unrelated places.
Random::Random(std::uint64_t seed, Stream stream)
    : state_(mixed(mixed(seed + golden_step) + golden_step * static_cast<std::uint64_t>(stream))) {}

std::uint64_t Random::bits() {
    state_ += golden_step;
    return mixed(state_);
}

double Random::uniform() { return static_cast<double>(bits() >> 11) * 0x1.0p-53; }

double Random::between(double low, double high) { return low + (high - low) * uniform(); }

std::uint64_t Random::below(std::uint64_t limit) {
    // The last, incomplete group of values would favour small results.
    const std::uint64_t usable = UINT64_MAX - UINT64_MAX % limit;
    std::uint64_t value = bits();
    while (value >= usable) value = bits();
    return value % limit;
}

double Random::normal() {
    if (has_spare_) {
        has_spare_ = false;
        return spare_;
    }
    // Polar method (Marsaglia, Bray 1964): a random point inside the unit circle gives two normal numbers.
    for (;;) {
        const double u = 2.0 * uniform() - 1.0;
        const double v = 2.0 * uniform() - 1.0;
        const double square = u * u + v * v;
        if (square >= 1.0 || square == 0.0) continue;
        const double factor = std::sqrt(-2.0 * natural_log(square) / square);
        spare_ = v * factor;
        has_spare_ = true;
        return u * factor;
    }
}

int Random::poisson(double mean) {
    // Counts arrivals with exponentially distributed gaps.
    int count = 0;
    for (double time = -natural_log(1.0 - uniform()); time < mean; time -= natural_log(1.0 - uniform())) ++count;
    return count;
}

double natural_log(double x) {
    int exponent = 0;
    double part = std::frexp(x, &exponent);  // x = part * 2^exponent, 0.5 <= part < 1
    if (part < 0.70710678118654752) {
        part *= 2.0;
        --exponent;
    }
    // ln(part) = 2 atanh(y) = 2 (y + y^3/3 + y^5/5 + ...) with |y| < 0.172
    const double y = (part - 1.0) / (part + 1.0);
    const double square = y * y;
    double sum = 0.0;
    for (int k = 23; k >= 1; k -= 2) sum = sum * square + 1.0 / k;
    return 2.0 * y * sum + exponent * 0.69314718055994531;
}

}  // namespace kfs
