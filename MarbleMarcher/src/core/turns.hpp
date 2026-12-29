// Sine and cosine for the simulation. The functions of the system library may differ in the last bit from one version
// to the next, and compilers replace them by constants; both would make a replay end somewhere else.
#pragma once

#include "core/glsl_types.hpp"

namespace marble {

inline constexpr real pi = 3.14159265358979323846;

struct SineCosine {
    real sine;
    real cosine;
};

// Angle in full turns: 0.25 is a right angle. Exact for all multiples of a quarter, error below 1e-15 elsewhere.
SineCosine onCircle(real turns);

}  // namespace marble
