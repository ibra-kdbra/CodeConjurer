// Surfaces whose distance is known exactly, and a small random generator with a fixed sequence.
#pragma once

#include <cstdint>
#include <random>

#include "core/marble.hpp"

namespace marble::testing_shapes {

class Plane : public Surface {
public:
    real height = 0;
    real climbing = 0;  // speed upwards
    real clearance(const vec3& p) const override { return p.y - height; }
    Slope slope(const vec3& p) const override { return {p.y - height, {0, 1, 0}, 1e300}; }
    vec3 drift(const vec3&) const override { return {0, climbing, 0}; }
    bool moves() const override { return climbing != 0; }
};

// A floor and a ceiling that come together.
class Press : public Surface {
public:
    real floor = -2, ceiling = 2;
    real speed = 0;
    real clearance(const vec3& p) const override { return min(p.y - floor, ceiling - p.y); }
    Slope slope(const vec3& p) const override {
        const real low = p.y - floor, high = ceiling - p.y;
        return {min(low, high), {0, low < high ? 1.0 : -1.0, 0}, abs(high - low) / 2};
    }
    vec3 drift(const vec3& p) const override { return {0, p.y < (floor + ceiling) / 2 ? speed : -speed, 0}; }
    bool moves() const override { return speed != 0; }
};

class HollowBall : public Surface {
public:
    real radius = 20;
    real clearance(const vec3& p) const override { return radius - length(p); }
    Slope slope(const vec3& p) const override {
        const real away = length(p);
        return {radius - away, away > 0 ? p * (-1.0 / away) : vec3(0, 1, 0), 0};
    }
};

class Ball : public Surface {
public:
    real radius = 1;
    real clearance(const vec3& p) const override { return length(p) - radius; }
    Slope slope(const vec3& p) const override {
        const real away = length(p);
        return {away - radius, away > 0 ? p * (1.0 / away) : vec3(0, 1, 0), 1e300};
    }
};

// A wall of the given thickness in the plane x = 0.
class Wall : public Surface {
public:
    real thickness = 0.1;
    real clearance(const vec3& p) const override { return abs(p.x) - thickness / 2; }
    Slope slope(const vec3& p) const override {
        return {abs(p.x) - thickness / 2, {p.x < 0 ? -1.0 : 1.0, 0, 0}, 1e300};
    }
};

class Dice {
public:
    explicit Dice(std::uint32_t seed) : engine_(seed) {}
    real between(real low, real high) { return low + (high - low) * (engine_() / 4294967296.0); }
    int whole(int below) { return static_cast<int>(engine_() % static_cast<std::uint32_t>(below)); }
    vec3 inCube(real half) { return {between(-half, half), between(-half, half), between(-half, half)}; }
    vec3 direction() {
        for (;;) {
            const vec3 v = inCube(1);
            const real size = length(v);
            if (size > 0.1 && size < 1) return v / size;
        }
    }

private:
    std::mt19937 engine_;
};

}  // namespace marble::testing_shapes
