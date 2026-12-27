#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "hailstone/natural.hpp"

namespace hailstone {

// A positive integer kept in groups of 18 decimal digits. Tripling, halving and printing all take time
// proportional to the length, so a printed sequence never pays for a binary to decimal conversion.
class DecimalValue {
public:
    explicit DecimalValue(const Natural& value);

    bool is_even() const noexcept { return (groups_[0] & 1) == 0; }
    bool is_one() const noexcept { return groups_.size() == 1 && groups_[0] == 1; }
    std::size_t digit_count() const noexcept;

    void triple_and_add_one();
    void halve() noexcept;  // rounds down

    int compare(const DecimalValue& other) const noexcept;

    // Writes digit_count() characters and returns the position after them.
    char* write(char* out) const noexcept;
    std::string to_string() const;
    Natural to_natural() const;

private:
    std::vector<std::uint64_t> groups_;  // least significant first, each below 10^18, never empty
};

}  // namespace hailstone
