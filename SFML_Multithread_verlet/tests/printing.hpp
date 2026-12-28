#pragma once

#include <ostream>

#include "verlet/scene.hpp"

namespace verlet {

/// Lets GoogleTest show the name of a scene instead of its bytes.
inline void PrintTo(SceneKind kind, std::ostream* out) { *out << name_of(kind); }

}  // namespace verlet
