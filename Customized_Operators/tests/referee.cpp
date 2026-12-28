// Prints random calculations with their results. referee.py repeats them in Python and compares.
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <random>
#include <stdexcept>

#include <opword/arithmetic.hpp>
#include <opword/tolerance.hpp>

using namespace opword::words;

int main()
{
    std::mt19937_64 random(4711);
    std::uniform_real_distribution<double> fraction(-1.0, 1.0);

    for (int i = 0; i < 20000; ++i) {
        double const a = std::ldexp(fraction(random), static_cast<int>(random() % 40) - 20);
        double const b = random() % 20 == 0 ? 0.0 : a + std::ldexp(a * fraction(random), -static_cast<int>(random() % 12));
        double const r = std::ldexp(std::fabs(fraction(random)), -static_cast<int>(random() % 12));
        double const d = random() % 2 ? 0.0 : std::ldexp(std::fabs(fraction(random)), -static_cast<int>(random() % 30));
        std::printf("near %a %a %a %a %d\n", a, b, r, d, static_cast<int>(static_cast<bool>(a <near(r, d)> b)));
    }
    for (int i = 0; i < 10000; ++i) {
        std::int64_t const a = static_cast<std::int64_t>(random() >> (random() % 63)) * (random() % 2 ? 1 : -1);
        std::int64_t const b = random() % 2 ? a + static_cast<std::int64_t>(random() % 7) - 3 : a / 16 * 15;
        double const r = std::ldexp(1.0, -static_cast<int>(random() % 60));  // exact, so exact fractions are the referee
        double const d = static_cast<double>(random() % 4);
        std::printf("near64 %" PRId64 " %" PRId64 " %a %a %d\n", a, b, r, d,
                    static_cast<int>(static_cast<bool>(a <near(r, d)> b)));
    }
    for (int i = 0; i < 20000; ++i) {
        std::int64_t const base = static_cast<std::int64_t>(random() >> (random() % 63 + 1)) * (random() % 2 ? 1 : -1);
        unsigned const exponent = static_cast<unsigned>(random() % 70) >> (random() % 6);
        try {
            std::int64_t const power = base /xx/ exponent;
            std::printf("power %" PRId64 " %u %" PRId64 "\n", base, exponent, power);
        } catch (std::overflow_error const&) {
            std::printf("power %" PRId64 " %u overflow\n", base, exponent);
        }
    }
    for (int i = 0; i < 20000; ++i) {
        std::int64_t const a = static_cast<std::int64_t>(random() >> (random() % 64));
        std::uint64_t const b = (random() >> (random() % 64)) | 1U;
        std::printf("modulus %" PRId64 " %" PRIu64 " %" PRIu64 "\n", a, b, a /mod/ b);
    }
}
