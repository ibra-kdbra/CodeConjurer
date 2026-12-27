#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "hailstone/natural.hpp"

namespace hailstone {

inline constexpr std::uint64_t default_max_digits = 100'000;

// Reads a start value: decimal digits with an optional leading '+', leading zeros and '_' between two digits,
// hexadecimal with 0x, or a power A^B, A^B+C, A^B-C. Blanks around the number are ignored. The result is at
// least 1. Values with more than `max_digits` decimal digits are refused (0: no limit); the size of a power is
// checked before the power is computed.
// Throws Error with kind not_a_number, not_positive or too_long and a text that names the word and the reason.
Natural parse_start(std::string_view text, std::uint64_t max_digits = default_max_digits);

// Reads a plain decimal count (digits only) between `least` and `most`.
// `what` names the count in the error text, for example "--threads".
std::uint64_t parse_count(std::string_view text, std::uint64_t least, std::uint64_t most, std::string_view what);

// The word in single quotes, shortened when it is long, with control characters and stray bytes escaped.
std::string quoted(std::string_view word);

}  // namespace hailstone
