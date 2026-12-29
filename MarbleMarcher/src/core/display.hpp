// What is written over the picture while playing.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/course.hpp"
#include "core/overlay.hpp"

namespace marble {

struct DisplayFacts {
    const Course* course = nullptr;
    const Scene* scene = nullptr;            // for the arrow
    std::optional<std::int64_t> runSteps;    // sum of the levels before, in a complete run
    std::optional<double> pictures;          // per second
    std::optional<bool> record;              // after the flag: was it a new best time?
    int level = 0;
    int stepsShown = 0;                      // since the level was opened, for the name at the beginning
    const Tricks* tricks = nullptr;          // shown if any is on
    std::vector<std::string> messages;
};

// Direction to the flag as the player sees it: x to the right, y upwards, z away from the camera.
vec3 towardsFlag(const Scene& scene);

void drawDisplay(Overlay& overlay, int width, int height, const DisplayFacts& facts);

}  // namespace marble
