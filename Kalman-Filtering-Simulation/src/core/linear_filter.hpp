#pragma once

#include <vector>

#include "fix_history.hpp"
#include "fix_watch.hpp"
#include "gaussian.hpp"

namespace kfs {

/// Kalman filter with position and velocity along both axes, whose velocity wanders at random (white noise
/// acceleration, Bar-Shalom et al., section 6.2). Only GPS fits into a linear model; the gyro and the beacons are
/// ignored.
///
/// One noise level cannot serve both a straight road and a sharp corner. Two filters, a steady and an agile one,
/// therefore run side by side as "interacting multiple models" (Blom, Bar-Shalom 1988; Bar-Shalom et al., section
/// 11.6). How well each has predicted the last fixes decides how much it counts.
class LinearFilter final : public Filter {
public:
    /// Slower than this, the direction of travel is noise and no heading is reported.
    static constexpr double slowest_with_heading = 0.5;  // m/s

    explicit LinearFilter(const FilterConfig& config);

    Judgement gyro(double time, double rate) override;
    Judgement gps(double time, Eigen::Vector2d position) override;
    std::vector<Judgement> scan(double time, const std::vector<Detection>& detections) override;
    void advance(double time) override;
    std::optional<Estimate> estimate() const override;
    double nees(const Truth& truth) const override;
    int components() const override { return 4; }
    int restarts() const override { return restarts_; }
    double conditioning() const override;

private:
    struct Mode {
        double noise = 0.0;   // velocity noise
        double weight = 1.0;  // probability that the vehicle drives this way
        Gaussian<4> state;    // x, y, velocity x, velocity y
    };
    using Modes = std::vector<Mode>;

    void start(const Gaussian<4>& state);
    void start_from_fixes();
    static Modes mixed(const Modes& modes, double seconds);
    static Gaussian<4> combined(const Modes& modes);

    FilterConfig config_;
    FixHistory fixes_;
    FixWatch watch_;
    Modes at_fix_;  // right after the last accepted fix; empty without an estimate
    double fix_time_ = 0.0;
    Modes modes_;  // the same, predicted to time_
    double time_ = 0.0;
    int restarts_ = 0;
};

}  // namespace kfs
