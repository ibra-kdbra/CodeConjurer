// Numbers as text, independent of the language settings of the system.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace base {

/// A decimal number that is read completely and is finite: "5", "-0.25", "1e3". Everything else gives no value.
std::optional<double> parseDecimal(std::string_view text);

/// A whole number without decimal point, read completely.
std::optional<long long> parseInteger(std::string_view text);

/// With a fixed number of digits after the point: formatDecimal(1.5, 2) is "1.50".
std::string formatDecimal(double value, int digits);

}  // namespace base
