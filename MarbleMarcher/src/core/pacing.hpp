// From real time to steps, and the picture resolution that keeps the pictures fluent.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "core/shape.hpp"

namespace marble {

// Tells how many steps are due. Works with whole nanoseconds, so nothing is lost however the time is cut up.
class StepClock {
public:
    static constexpr std::int64_t second = 1'000'000'000;
    static constexpr std::int64_t longestGap = second / 4;  // time beyond this is dropped: the game stands still

    int advance(std::int64_t nanoseconds) {
        waiting_ += std::clamp<std::int64_t>(nanoseconds, 0, longestGap) * stepsPerSecond;
        const std::int64_t steps = waiting_ / second;
        waiting_ -= steps * second;
        return static_cast<int>(steps);
    }
    // Position of the present moment between the last step and the next one, 0 to 1.
    double part() const { return static_cast<double>(waiting_) / static_cast<double>(second); }
    void reset() { waiting_ = 0; }

private:
    std::int64_t waiting_ = 0;  // in units of 1/60 ns
};

// Chooses the picture resolution (percent of the window) from the time the graphics card needs for one picture.
class Resolution {
public:
    static constexpr int lowest = 25;
    static constexpr int highest = 100;            // of the automatic mode
    static constexpr double target = 1.0 / 60 * 0.75;  // leaves time for the text and the rest of the system
    static constexpr int window = 12;              // pictures between two decisions

    int percent() const { return percent_; }
    void start(int percent) { percent_ = percent; count_ = 0; sum_ = 0; }

    // Returns true if the resolution has changed.
    bool measured(double seconds) {
        sum_ += seconds;
        if (seconds > target * 4) {  // far too slow: do not wait for more of these
            count_ = 0;
            sum_ = 0;
            const int before = percent_;
            percent_ = std::max(static_cast<int>(percent_ * 0.6), lowest);
            return percent_ != before;
        }
        if (++count_ < window) {
            return false;
        }
        const double mean = sum_ / count_;
        count_ = 0;
        sum_ = 0;
        // Between 65 % and 105 % of the target nothing happens, so that it does not swing to and fro.
        if (mean <= 0 || (mean > target * 0.65 && mean < target * 1.05)) {
            return false;
        }
        const double wanted = percent_ * std::sqrt(target * 0.85 / mean);
        const int next = std::clamp(static_cast<int>(std::clamp(wanted, percent_ * 0.6, percent_ * 1.15)), lowest, highest);
        const bool changed = next != percent_;
        percent_ = next;
        return changed;
    }

private:
    int percent_ = 50;
    int count_ = 0;
    double sum_ = 0;
};

}  // namespace marble
