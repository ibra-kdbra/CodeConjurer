// What the marble can touch. The physics only knows this interface, so it can be tested with shapes whose exact
// solution is known.
#pragma once

#include "core/glsl_types.hpp"

namespace marble {

class Surface {
public:
    struct Slope {
        real distance;  // never more than the distance to the surface, negative inside
        vec3 outward;   // unit vector in which this distance grows
        real steady;    // so far around p the solid does not cross the plane at a right angle to `outward` that lies
                        // `distance` away from p
    };

    virtual ~Surface() = default;

    virtual real clearance(const vec3& p) const = 0;
    // The clearance of `count` points (at most 8), for surfaces that can do better than one after the other.
    virtual void clearances(const vec3* points, int count, real* results) const {
        for (int i = 0; i < count; ++i) results[i] = clearance(points[i]);
    }
    virtual Slope slope(const vec3& p) const = 0;
    // Speed, per second, of the solid at a point on its surface.
    virtual vec3 drift(const vec3&) const { return {}; }
    virtual bool moves() const { return false; }
};

struct Touch {
    bool found = false;
    bool certain = true;  // false: the search was given up because it took too long
    real distance = 0;  // to the surface if found, else a lower bound
    vec3 point;
    vec3 outward;
};

// The nearest point of the surface that is closer to `from` than `reach`, exact to `tolerance`.
//
// The distance of a folded shape may be too small near places where a mirror cuts through a solid. A marble that
// trusted it would be stopped by something that nobody can see. So the point the distance promises is looked up, and
// if nothing is there, the surroundings are searched in cubes down to the size `grain`. From each cube of that size
// the surface is reached by following the distance downwards; since the nearest point of a surface is a minimum, a
// coarse net of such points is enough for a distance that is much more exact than the net. With a grain below the
// tolerance the search is complete, unless it needs more than `budget` calls of the distance function.
Touch nearestTouch(const Surface& surface, const vec3& from, real reach, real tolerance, real grain, int budget = 6000);

}  // namespace marble
