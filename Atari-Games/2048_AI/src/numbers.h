#pragma once

#include <optional>
#include <string>

/// Numbers in texts, the same in every language setting.
namespace ai2048 {

/// Digits with an optional minus, nothing else.
std::optional<long long> whole_number(const std::string& text);
/// A finite number such as 0.005 or 1e-3, nothing else.
std::optional<double> real_number(const std::string& text);
/// With at most this many digits after the point and without zeros at the end: "12.5"
std::string short_number(double number, int digits);
/// Always this many digits after the point: "12.50"
std::string fixed_number(double number, int digits);

} // namespace ai2048
