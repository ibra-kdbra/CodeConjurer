// Numbers as text and text as numbers, the same in every language setting.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace trig {

/// Reads a decimal number such as "-1.5" or "2e3". The whole text has to be the number, and it has to be finite.
std::optional<double> parseDecimal(std::string_view text);

/// A whole number without a sign.
std::optional<int> parseCount(std::string_view text);

/// The shortest form with at most this many significant digits: "0.5", "1.57079632679", "1e+20". Never "-0".
std::string formatNumber(double value, int digits = 12);

/// A fixed number of digits after the decimal point: "0.50". Never "-0.00".
std::string formatFixed(double value, int decimals);

/// Replaces the hyphen by a real minus sign for pictures.
std::string withMinusSign(std::string text);

}  // namespace trig
