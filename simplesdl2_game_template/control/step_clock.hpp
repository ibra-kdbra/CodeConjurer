// Turns real time into steps of the simulation.
#pragma once

#include <algorithm>

namespace muster {

class StepClock {
public:
    explicit StepClock(int stepsPerSecond) : length_(1.0 / stepsPerSecond) {}

    // `seconds` have passed. Returns how many steps are due. After a long pause at most a quarter of a second is made up.
    int pass(double seconds) {
        pending_ += std::clamp(seconds, 0.0, longestPause);
        const int due = static_cast<int>(pending_ / length_ + 1e-9);
        pending_ = std::max(0.0, pending_ - due * length_);
        return due;
    }
    // How far the time has gone on after the last step, from 0 to 1.
    double fraction() const { return std::min(1.0, pending_ / length_); }

    static constexpr double longestPause = 0.25;

private:
    double length_;
    double pending_ = 0;
};

}  // namespace muster
