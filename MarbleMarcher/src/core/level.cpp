#include "core/level.hpp"

#include "core/turns.hpp"

namespace marble {
namespace {

void addMirror(Shape& shape, const vec3& towards, real distance = 0) {
    Mirror& mirror = shape.mirrors.at(static_cast<std::size_t>(shape.mirrorCount++));
    mirror.normal = normalize(towards);
    mirror.distance = distance;
}

// Folds everything around the y axis into one of 2n equal wedges next to the x axis.
void addWheel(Shape& shape, int n) {
    addMirror(shape, {0, 0, 1});
    for (int widest = n; widest > 1;) {  // in units of half a turn / n
        const int plane = (widest + 1) / 2;
        const SineCosine angle = onCircle(plane / (2.0 * n));
        addMirror(shape, {angle.sine, 0, -angle.cosine});
        widest = plane;
    }
}

}  // namespace

bool setSymmetry(Shape& shape, std::string_view name) {
    Shape made = shape;
    made.mirrors = {};
    made.mirrorCount = 0;
    if (name == "cube" || name == "sponge") {
        // The 48 symmetries of a cube: x >= y >= z >= 0.
        addMirror(made, {1, 0, 0});
        addMirror(made, {0, 1, 0});
        addMirror(made, {0, 0, 1});
        addMirror(made, {1, -1, 0});
        addMirror(made, {1, 0, -1});
        addMirror(made, {0, 1, -1});
        if (name == "sponge") {
            addMirror(made, {0, 0, 1}, 1.0 / 3.0);  // the cubes in the middle of the edges
        }
    } else if (name == "pyramid") {
        // Tetrahedron with one corner at the top (0 1 0): every corner is folded onto the top.
        const real low = -1.0 / 3.0;
        const real out = 2.0 * std::sqrt(2.0) / 3.0;
        for (int corner = 0; corner < 3; ++corner) {
            const SineCosine angle = onCircle(corner / 3.0);
            addMirror(made, vec3(0, 1, 0) - vec3(out * angle.cosine, low, out * angle.sine));
        }
    } else if (name == "crystal") {
        // Mirrors of the icosahedron.
        const real golden = (1.0 + std::sqrt(5.0)) / 2.0;
        addMirror(made, {1, 0, 0});
        addMirror(made, {0, 1, 0});
        addMirror(made, {0, 0, 1});
        addMirror(made, {-golden, golden - 1.0, 1.0});
        addMirror(made, {1.0, -golden, golden - 1.0});
        addMirror(made, {golden - 1.0, 1.0, -golden});
    } else if (name.substr(0, 5) == "wheel" && name.size() == 6 && name[5] >= '3' && name[5] <= '9') {
        addWheel(made, name[5] - '0');
        addMirror(made, {0, 1, 0});
    } else {
        return false;
    }
    shape = made;
    return true;
}

Goal Level::goal() const {
    Goal goal;
    goal.foot = flag;
    goal.up = planet && length(flag) > 0 ? normalize(flag) : vec3(0, 1, 0);
    return goal;
}

std::uint16_t Level::startHeading() const {
    const real turns = heading / 360.0;
    return static_cast<std::uint16_t>(static_cast<std::int64_t>(std::floor(turns * 65536.0 + 0.5)) & 0xffff);
}

vec3 Level::startNorth() const {
    World world;
    world.planet = planet;
    return levelled({0, 0, -1}, upAt(world, start));
}

bool Level::lost(const vec3& at) const {
    if (planet) {
        return !(length(at) <= limit);
    }
    return !(at.y >= limit);
}

}  // namespace marble
