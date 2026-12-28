#pragma once

#include <cmath>

namespace kfs {

constexpr double pi = 3.14159265358979323846;

constexpr double to_radians(double degrees) { return degrees * (pi / 180.0); }
constexpr double to_degrees(double radians) { return radians * (180.0 / pi); }

/// The same direction in the range (-pi, pi]. Every difference of two angles has to go through this.
inline double wrap_angle(double angle) {
    const double wrapped = std::remainder(angle, 2.0 * pi);
    return wrapped <= -pi ? pi : wrapped;
}

}  // namespace kfs
