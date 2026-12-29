// Where the picture is taken from, and the scene that belongs to a level.
#pragma once

#include "core/level.hpp"
#include "core/scene.hpp"

namespace marble {

struct View {
    vec3 eye;
    vec3 right{1, 0, 0};
    vec3 up{0, 1, 0};
    vec3 ahead{0, 0, -1};
};

inline constexpr real fieldOfViewDegrees = 60;  // vertical

// A view from `eye` to `target` whose upper edge points to `up`.
View lookAt(const vec3& eye, const vec3& target, const vec3& up);

// Behind and above the marble. `pitch` in degrees, `distance` in marble radii. Comes closer if something is between
// marble and camera; `reached` tells the distance that was possible.
struct Chase {
    real heading = 0;  // full turns
    real pitch = 24;
    real distance = 14;
};
View chaseView(const Surface& surface, const vec3& marble, real radius, const vec3& up, const vec3& north,
               const Chase& chase, real* reached = nullptr);

// Round the whole landscape; `part` runs from 0 to 1.
View flightView(const Level& level, real part);
// Radius around the origin in which the interesting part of the landscape lies.
real landscapeReach(const Level& level);

// Fills in everything but camera, marble position and wave of the flag.
Scene sceneOf(const Level& level, const Landscape& landscape);
void aim(Scene& scene, const View& view, int width, int height);

}  // namespace marble
