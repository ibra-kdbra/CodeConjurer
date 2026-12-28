#pragma once

#include <cstddef>
#include <optional>

#include "kfs/filter.hpp"

namespace kfs {

/// Adds up numbers and gives their mean; nothing without numbers.
class Mean {
public:
    void add(double value) {
        sum_ += value;
        ++count_;
    }
    std::size_t count() const { return count_; }
    std::optional<double> value() const {
        return count_ == 0 ? std::nullopt : std::optional<double>(sum_ / static_cast<double>(count_));
    }
    std::optional<double> root() const;  ///< the square root of the mean

private:
    double sum_ = 0.0;
    std::size_t count_ = 0;
};

struct SensorCounts {
    std::size_t taken = 0;
    std::size_t used = 0;
    std::size_t starting = 0;
    std::size_t rejected = 0;
    std::size_t unassigned = 0;
    std::size_t unknown = 0;
    std::size_t too_close = 0;
    std::size_t ignored = 0;
    std::size_t faulty = 0;       ///< wrong fixes and false detections; the simulation knows
    std::size_t faulty_used = 0;  ///< those that the filter has believed
    Mean nis;                     ///< of the used measurements

    void add(const Judgement& judgement, bool is_faulty);
};

/// Errors of the estimate against the truth, one sample per simulation step that has an estimate.
struct Statistics {
    std::size_t steps = 0;                ///< all steps
    std::size_t steps_with_estimate = 0;  ///< the ones that count below
    Mean square_x, square_y;              ///< m^2
    Mean square_heading;                  ///< rad^2
    Mean square_speed;                    ///< (m/s)^2
    Mean nees;                            ///< whole state
    Mean position_nees;                   ///< x and y, 2 expected
    double largest_position_error = 0.0;
    std::optional<double> final_offset_error;  ///< rad/s
    std::optional<double> first_estimate_time;
    double worst_conditioning = 1.0;  ///< see Filter::conditioning()

    SensorCounts gps, gyro, scanner;
    std::size_t wrong_beacons = 0;  ///< detections used for a beacon that they do not come from
    int restarts = 0;

    std::optional<double> position_rmse() const;  ///< in two dimensions

    void add(const Estimate& estimate, const Truth& truth, double state_nees);
};

/// The value that a chi-square distributed number with this many degrees of freedom stays below with the probability
/// that a normal number stays below `normal_quantile` (Wilson-Hilferty approximation, good for large numbers).
double chi_square_quantile(double freedom, double normal_quantile);

}  // namespace kfs
