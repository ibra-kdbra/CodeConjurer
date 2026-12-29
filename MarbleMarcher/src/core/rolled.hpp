// How far the marble has turned while rolling. Only the pictures use it; the run does not depend on it.
#pragma once

#include <cmath>

#include "core/glsl_types.hpp"

namespace marble {

// The axes that are drawn into the marble, as seen from the world.
struct Rolled {
    vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};

    // Rolls on without slipping: `moved` is the way of the centre.
    void roll(const vec3& moved, const vec3& up, real radius) {
        const vec3 along = moved - up * dot(moved, up);
        const real way = length(along);
        if (!(way > 1e-9 * radius)) return;
        const vec3 axis = cross(up, along) / way;
        const real angle = way / radius;
        const real c = std::cos(angle), s = std::sin(angle);
        const auto turned = [&](const vec3& v) { return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c)); };
        // Kept at right angles, so that rounding errors do not add up.
        x = normalize(turned(x));
        const vec3 next = turned(y);
        y = normalize(next - x * dot(x, next));
        z = cross(x, y);
    }
};

}  // namespace marble
