// The walking figure: a body, its skeleton of 17 bones and its walk, all from formulas.
#pragma once

#include "lanthorn/animation.h"
#include "lanthorn/mesh.h"

namespace lanthorn {

// The body stands on y = -size.y / 2 and looks along z, so it fills its size like every other shape.
Mesh make_figure(const Shape& shape);

// One round of two steps in one second. The figure walks on the spot; to move over the ground without sliding it needs a speed of
// walk_length() * size.y units per second.
Animation make_walk();
float walk_length();

}  // namespace lanthorn
