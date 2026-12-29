// Tables of values.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "trig/files.hpp"
#include "trig/functions.hpp"
#include "trig/marks.hpp"

namespace trig {

inline constexpr double mostRows = 10'000'000;

/// The numbers low, low + step, ... up to high. If the step fits, high is the last one, whatever the rounding of the computer does.
class Steps {
public:
    /// Nothing and a reason if there would be too many numbers or the step is too small to make a difference.
    static std::optional<Steps> make(Amount low, Amount high, Amount step, std::string& error);
    /// The multiples of the step between the two limits.
    static std::optional<Steps> multiples(Amount low, Amount high, Amount step, std::string& error);

    long long count() const { return count_; }
    Amount at(long long i) const;

private:
    bool ofPi_ = false;
    // The numbers are (first_ + i * step_) / divisor_. For decimal numbers all three are whole, so 0.1 * 3 is 0.3.
    double first_ = 0;
    double step_ = 1;
    double divisor_ = 1;
    long long count_ = 0;
};

/// A tenth of the distance of the large marks of a picture with this range.
Amount usualStep(Meaning meaning, double low, double high);

enum class TableFormat { Text, Csv };

/// Writes one row for each number: the number itself and the values of the functions. A value that is not defined is an empty field in CSV and
/// "-" in text. Problems of the file come out of its commit().
void writeTable(const std::vector<Function>& functions, Unit unit, const Steps& steps, TableFormat format, OutputFile& file);

}  // namespace trig
