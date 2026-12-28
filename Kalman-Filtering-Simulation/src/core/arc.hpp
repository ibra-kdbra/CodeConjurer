#pragma once

#include <cmath>

namespace kfs {

/// sin(x) / x, also at 0.
inline double sinc(double x) { return std::abs(x) < 1e-4 ? 1.0 - x * x / 6.0 : std::sin(x) / x; }

/// The derivative of sinc.
inline double sinc_slope(double x) {
    return std::abs(x) < 1e-3 ? -x / 3.0 + x * x * x / 30.0 : (std::cos(x) - std::sin(x) / x) / x;
}

}  // namespace kfs
