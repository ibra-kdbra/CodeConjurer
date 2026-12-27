// Turns the irregular times between two pictures into whole steps of the rules.
#pragma once

#include "match.h"

#include <cmath>

namespace pong {

// After a pause of the computer no more than this is caught up.
constexpr double kLongestDelay = 0.1;

class StepClock {
public:
    // The number of steps that are due. What is left of `seconds` is kept for the next call.
    long stepsFor(double seconds) {
        steps_ += seconds * kStepsPerSecond;
        // Many small pieces add up to a whole step only roughly.
        const double due = std::floor(steps_ + 1e-6);
        steps_ -= due;
        return static_cast<long>(due);
    }

private:
    double steps_ = 0;
};

} // namespace pong
