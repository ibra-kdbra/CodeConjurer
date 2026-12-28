#pragma once

#include <algorithm>

namespace kfs::viewer {

/// Decides how many simulation steps belong to a picture, so that simulated time follows the clock however often the
/// screen is drawn.
class Pacer {
public:
    /// After a longer pause than this, for example while the window was being moved, the rest is not caught up.
    static constexpr double longest_pause = 0.1;  // s
    static constexpr int most_steps = 1000;       // per picture

    /// `elapsed` is the real time since the last call, `speed` the simulated time per real time.
    int steps_due(double elapsed, double speed, double step_seconds) {
        owed_ += std::clamp(elapsed, 0.0, longest_pause) * speed;
        const int steps = static_cast<int>(std::min(owed_ / step_seconds + 1e-9, static_cast<double>(most_steps)));
        owed_ = steps == most_steps ? 0.0 : std::max(0.0, owed_ - steps * step_seconds);
        return steps;
    }

    void reset() { owed_ = 0.0; }

private:
    double owed_ = 0.0;  // simulated seconds
};

}  // namespace kfs::viewer
