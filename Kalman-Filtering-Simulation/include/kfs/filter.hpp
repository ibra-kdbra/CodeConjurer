#pragma once

#include <Eigen/Core>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace kfs {

// Everything in this file uses metres, seconds and radians.

enum class FilterKind {
    linear,     ///< position and velocity from GPS alone
    extended,   ///< position, heading, speed and gyro offset from all sensors, linearised with derivatives
    unscented,  ///< the same state, linearised with sigma points
};

constexpr FilterKind all_filters[] = {FilterKind::linear, FilterKind::extended, FilterKind::unscented};

const char* name_of(FilterKind kind);  ///< "lkf", "ekf", "ukf"
std::optional<FilterKind> filter_from_name(std::string_view name);

/// What a filter knows about the vehicle and its sensors before the first measurement.
struct FilterConfig {
    // Assumed standard deviations of the sensors. Values close to 0 are raised to a small minimum.
    double gps_noise = 3.0;
    double gyro_noise = 1e-3;
    double range_noise = 1.0;
    double bearing_noise = 0.02;

    std::optional<double> gyro_rate;  ///< samples per second; nothing if there is no gyro
    double offset_walk = 0.0;         ///< change of the gyro offset, per square root of a second
    double offset_sd = 0.09;          ///< at the start

    // Process noise per square root of a second.
    double speed_noise = 1.0;
    double turn_noise = 0.0035;      ///< with a gyro
    double free_turn_noise = 0.44;   ///< without
    double velocity_noise = 2.0;         ///< linear filter, each axis, while the vehicle turns or changes its speed
    double steady_velocity_noise = 0.2;  ///< the same while it goes straight on; equal values switch the choice off

    double max_speed = 15.0;  ///< of the vehicle; helps to tell possible fixes from faulty ones
    double gate_probability = 0.999;
    bool gate = true;  ///< false: every measurement is believed

    std::vector<Eigen::Vector2d> beacons;  ///< beacon number n is entry n - 1
    double scan_range = 80.0;              ///< largest distance at which the scanner sees a beacon
    bool scan_has_identity = true;

    bool starts_backwards = false;

    struct Start {
        Eigen::Vector2d position{0, 0};
        double heading = 0.0;
        double speed = 0.0;
        double position_sd = 1.0;
        double heading_sd = 0.1;
        double speed_sd = 1.0;
    };
    std::optional<Start> start;  ///< without it the filter finds its start itself
};

struct Estimate {
    double x = 0.0;
    double y = 0.0;
    double speed = 0.0;
    std::optional<double> heading;      ///< the linear filter has none near standstill
    std::optional<double> gyro_offset;  ///< only with a gyro, and not in the linear filter

    // Standard deviations claimed by the filter.
    double sd_x = 0.0;
    double sd_y = 0.0;
    double sd_speed = 0.0;
    std::optional<double> sd_heading;
    std::optional<double> sd_gyro_offset;

    Eigen::Matrix2d position_covariance = Eigen::Matrix2d::Zero();
};

/// The true values, to judge an estimate.
struct Truth {
    double x = 0.0;
    double y = 0.0;
    double heading = 0.0;
    double speed = 0.0;
    double gyro_offset = 0.0;
};

/// Larger measurements are treated like infinity, so that no calculation can overflow.
constexpr double largest_measurement = 1e9;

/// One echo of the beacon scanner.
struct Detection {
    double range = 0.0;
    double bearing = 0.0;    ///< relative to the heading, positive to the left
    std::size_t beacon = 0;  ///< the number that the scanner reports, 0 if it does not know
};

enum class Verdict {
    used,        ///< has improved the estimate
    starting,    ///< there is no estimate yet; kept for finding the start
    rejected,    ///< too unlikely, see FilterConfig::gate_probability
    unassigned,  ///< no beacon fits, or more than one
    unknown,     ///< the beacon number is not on the map
    too_close,   ///< the direction to a beacon right beside the vehicle means nothing
    ignored,     ///< this filter does not use this sensor
    invalid,     ///< not a finite number, larger than largest_measurement, or a distance that is not positive
};
const char* name_of(Verdict verdict);

struct Judgement {
    Verdict verdict = Verdict::ignored;
    /// Normalised innovation squared, 2 on average for good measurements. The linear filter uses its agile version for it,
    /// so on straight stretches the average is lower.
    std::optional<double> nis;
    std::size_t beacon = 0;     ///< the beacon that the filter compared it with, 0 for none
};

/// A covariance matrix is no longer positive definite. The run is worthless from here on.
struct FilterError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Common interface of the filters. Time starts at 0 and never runs backwards: a time before the last one counts as
/// the last one, and one that is not finite, too. Every call first predicts over the time that has really passed.
class Filter {
public:
    virtual ~Filter() = default;

    /// `rate` is the mean turn rate since the previous sample (or since time 0).
    virtual Judgement gyro(double time, double rate) = 0;
    virtual Judgement gps(double time, Eigen::Vector2d position) = 0;
    virtual std::vector<Judgement> scan(double time, const std::vector<Detection>& detections) = 0;
    virtual void advance(double time) = 0;

    /// Nothing until the filter has found its start.
    virtual std::optional<Estimate> estimate() const = 0;

    /// Normalised estimation error squared of the whole state. On average it equals components() if the filter judges
    /// its own errors correctly. Requires an estimate.
    virtual double nees(const Truth& truth) const = 0;
    virtual int components() const = 0;

    /// How often the filter has given up its estimate and started anew.
    virtual int restarts() const = 0;

    /// Smallest eigenvalue of the correlation matrix, so that the units do not matter. Requires an estimate.
    virtual double conditioning() const = 0;
};

std::unique_ptr<Filter> make_filter(FilterKind kind, const FilterConfig& config);

/// 99.9 % limit and the like for chi-square with two degrees of freedom, which has a simple formula.
double chi_square_limit_2(double probability);

}  // namespace kfs
