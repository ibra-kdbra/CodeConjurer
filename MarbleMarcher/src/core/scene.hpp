// The files in src/shared, compiled as C++. The same files are the shader of the window.
//
// How the text fits both languages: INPUT declares a uniform in GLSL and a member here, READS is empty in GLSL and
// `const` here, `real` is float in GLSL and double here, and `whole` is an unsigned number of 32 bits in both.
#pragma once

#include "core/glsl_types.hpp"

#define READS const
#define INPUT(type, name) type name{};
#define INPUT_ARRAY(type, name, count) type name[count]{};

namespace marble {

// One landscape at one moment.
struct Landscape {
#include "shared/landscape_inputs.glsl"
#include "shared/landscape.glsl"
};

// A landscape with marble, flag, light and camera: everything that is needed for a picture.
struct Scene : Landscape {
#include "shared/picture_inputs.glsl"
#include "shared/materials.glsl"
#include "shared/picture.glsl"
};

}  // namespace marble

#undef INPUT_ARRAY
#undef INPUT
#undef READS
