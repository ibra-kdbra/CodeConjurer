#pragma once

#include <cstdint>

namespace kfs {

/// The independent sources of chance in a run. Each has its own sequence, so switching one sensor off does not change
/// the numbers that another one sees.
enum class Stream : std::uint64_t { gps_noise = 1, gps_faults, gyro, scanner, beacon_map, start_error };

/// Random numbers that this project defines completely. The distributions of the C++ standard library may turn the same
/// bits into other numbers with another compiler, and even the logarithm may differ in the last digit.
///
/// The bits come from SplitMix64 (Steele, Lea, Flood, "Fast splittable pseudorandom number generators", 2014).
class Random {
public:
    Random(std::uint64_t seed, Stream stream);

    std::uint64_t bits();

    double uniform();                                          ///< 0 <= result < 1
    double between(double low, double high);                   ///< low <= result <= high
    std::uint64_t below(std::uint64_t limit);                  ///< 0 ... limit - 1, limit > 0
    bool chance(double probability) { return uniform() < probability; }
    double normal();                                           ///< mean 0, standard deviation 1
    int poisson(double mean);                                  ///< number of rare events, for small means

private:
    std::uint64_t state_;
    double spare_ = 0.0;
    bool has_spare_ = false;
};

/// The natural logarithm for positive, finite numbers, computed with +, -, *, / only.
double natural_log(double x);

}  // namespace kfs
