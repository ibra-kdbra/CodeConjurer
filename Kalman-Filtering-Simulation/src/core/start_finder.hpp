#pragma once

#include <Eigen/Core>
#include <optional>
#include <vector>

#include "fix_history.hpp"
#include "motion_model.hpp"

namespace kfs {

/// Finds the first estimate of the extended and the unscented filter from measurements alone.
class StartFinder {
public:
    explicit StartFinder(const FilterConfig& config);

    /// Dead reckoning with the mean turn rate of the last `seconds`. Has to be told about all time that passes.
    void move(double turn_rate, double seconds);
    /// Corrects the heading of the dead reckoning.
    void turn(double angle);

    void add_fix(double time, const Eigen::Vector2d& position);
    FixHistory& fixes() { return fixes_; }

    /// Lays the dead-reckoned path through the last fixes that agree. Position, heading and speed follow from the
    /// shift, rotation and size that fit best. Heading and speed cannot be told from their opposites this way, so the
    /// vehicle is taken to go forward unless the configuration says otherwise. Nothing as long as the vehicle has not
    /// moved far enough to show its direction.
    std::optional<Gaussian<state_size>> from_fixes() const;

    /// Finds the only pose from which the beacons on the map look like this scan. Without beacon numbers it searches
    /// near the last fix, which another one has to confirm.
    std::optional<Gaussian<state_size>> from_scan(double time, const std::vector<Detection>& detections) const;

private:
    struct Match {
        std::size_t detection;
        Eigen::Vector2d beacon;
    };
    using Pose = Vector<3>;  // x, y, heading

    std::vector<Match> matches_at(const Pose& pose, const std::vector<Detection>& detections,
                                  const std::vector<std::vector<Eigen::Vector2d>>& candidates) const;
    std::optional<Gaussian<3>> refined(Pose pose, const std::vector<Detection>& detections,
                                       const std::vector<Match>& matches) const;

    FilterConfig config_;
    FixHistory fixes_;
    Fix now_;  // the dead reckoning; time and position are not used
};

}  // namespace kfs
