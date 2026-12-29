// The rolling marble: one step of 1/60 s at a time.
#pragma once

#include <cstdint>

#include "core/surface.hpp"

namespace marble {

// What the player does during one step. The camera angle is stored in 1/65536 of a turn, so that a replay holds
// exactly the number the simulation has used.
struct Steering {
    enum Key : std::uint8_t { ahead = 1, back = 2, left = 4, right = 8 };
    std::uint8_t keys = 0;
    std::uint16_t heading = 0;

    bool operator==(const Steering&) const = default;
};

// All lengths in marble radii, all times in seconds.
struct Feel {
    real gravity = 18.0;
    real pushOnGround = 28.8;
    real pushInAir = 14.4;
    real lossOnGround = 0.6;   // part of the speed per second
    real lossInAir = 0.3;
    real bounce = 0.2;         // part of the speed at a right angle to the surface that comes back
    real groundGap = 0.15;     // closer than this counts as "on the ground"
};

struct Goal {
    vec3 foot;
    vec3 up{0, 1, 0};
    static constexpr real reach = 2.45;   // from the axis of the pole, in marble radii
    static constexpr real height = 7.0;

    // Does the way from a to b touch the room around the pole?
    bool touchedBetween(const vec3& a, const vec3& b, real radius) const;
};

struct World {
    const Surface* surface = nullptr;
    real radius = 1;
    bool planet = false;        // down is the way to the origin
    const Goal* goal = nullptr;
    Feel feel;
    real touchGrain = 0.02;     // how fine the search for hidden contacts is, in radii; 1 or more: no search
};

struct Marble {
    vec3 at;
    vec3 speed;
    vec3 north{0, 0, -1};  // the direction of heading 0; carried along on planets
    bool touching = false; // met a surface at the end of the last step
    bool still = false;    // lies so quietly that it need not be calculated until a key is pressed

    // Around this point there is nothing solid within this radius, as the last search has shown. Only used for
    // landscapes that stand still.
    vec3 freeAt;
    real freeRadius = 0;
};

struct StepReport {
    bool onGround = false;
    bool crushed = false;
    bool goal = false;
    real hit = 0;   // largest speed at a right angle to a surface it met, in radii per second
};

vec3 upAt(const World& world, const vec3& at);
// Turns `north` so that it is at a right angle to `up`.
vec3 levelled(const vec3& north, const vec3& up);
// Unit vector of the camera's heading along the ground.
vec3 aheadOf(const vec3& north, const vec3& up, std::uint16_t heading);

StepReport moveMarble(Marble& marble, const World& world, const Steering& steering);

}  // namespace marble
