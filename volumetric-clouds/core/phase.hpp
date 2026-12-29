// How much light a droplet sends to which side.
#pragma once

#include "vec.hpp"

namespace nimbus {

// The phase function of Henyey and Greenstein; its integral over all directions is 1. `cosine` is 1 for light that goes
// straight on, g > 0 prefers this direction and g < 0 the opposite one.
inline double henyeyGreenstein(double g, double cosine) {
    const double root = std::sqrt(std::max(1e-9, 1 + g * g - 2 * g * cosine));
    return (1 - g * g) / (4 * pi * root * root * root);
}

// A mix of a forward and a backward lobe.
inline double cloudPhase(double forward, double backward, double backwardShare, double cosine) {
    return mix(henyeyGreenstein(forward, cosine), henyeyGreenstein(-backward, cosine), backwardShare);
}

}  // namespace nimbus
