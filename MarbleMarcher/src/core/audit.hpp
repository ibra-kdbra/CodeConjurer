// Tests a level: is the start free, can the flag be touched, is the distance function honest, does a run reach the flag?
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "core/level.hpp"
#include "core/replay.hpp"

namespace marble {

struct AuditSize {
    int points = 10000;   // random points for the distance function
    int moments = 20;     // of a moving landscape
};

// The problems of a level in words; empty if there are none. `run` may be missing. Gives up when `stop` becomes true.
std::vector<std::string> auditLevel(const Level& level, const Replay* run, const AuditSize& size = {},
                                    const std::atomic<bool>* stop = nullptr);

// Compares the distance function with surface points that have really been found. Returns the largest excess over the
// real distance (0 or a rounding error if the function is honest).
real distanceExcess(const Surface& surface, const vec3& centre, real reach, int points, std::uint32_t seed);

}  // namespace marble
