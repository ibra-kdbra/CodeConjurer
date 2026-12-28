#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace kfs {

// Everything in this file uses the units of scenario files: metres, seconds and, where a name ends in _deg, degrees.

struct Circle {
    double x = 0.0;
    double y = 0.0;
    double radius = 0.0;
};

struct Beacon {
    double x = 0.0;
    double y = 0.0;
};

struct Pose {
    double x = 0.0;
    double y = 0.0;
    double heading_deg = 0.0;
    double speed = 0.0;
};

struct VehicleSettings {
    Pose start;
    double wheelbase_m = 2.7;
    double max_speed = 15.0;
    double max_accel = 2.5;
    double max_steer_deg = 35.0;
    double steer_rate_deg_s = 60.0;
};

enum class FaultKind {
    jump,    ///< wrong by a fixed distance in a random direction
    origin,  ///< reports (0, 0), like a broken device that sends its default value
    stuck,   ///< repeats the last fix
};

struct GpsSettings {
    double rate_hz = 1.0;
    double noise_m = 3.0;  ///< standard deviation along each axis
    double fault_probability = 0.0;
    FaultKind fault_kind = FaultKind::jump;
    double fault_size_m = 100.0;
    std::vector<Circle> outages;
    bool outage_is_silent = true;  ///< false: faulty fixes in place of none
};

struct GyroSettings {
    double rate_hz = 10.0;
    double noise_deg_s = 0.05;
    double offset_deg_s = 0.0;
    double offset_walk_deg_s = 0.0;  ///< standard deviation of the offset's change after one second
};

struct BeaconSettings {
    double rate_hz = 5.0;
    double min_range_m = 1.0;
    double max_range_m = 80.0;
    double range_noise_m = 1.0;
    double bearing_noise_deg = 1.0;
    double field_of_view_deg = 360.0;
    double miss_probability = 0.0;
    double false_detections = 0.0;  ///< average number per scan
    bool identity = true;           ///< the scanner tells which beacon it sees
    std::vector<Beacon> fixed;
    std::size_t random_count = 0;
    double random_half_width_m = 0.0;
    Beacon random_centre;
};

struct FilterSettings {
    double gate_probability = 0.999;  ///< a good measurement passes the test with this probability

    // Process noise: the standard deviation that a quantity gathers in one second.
    double speed_noise = 1.0;
    double turn_noise_deg = 0.2;         ///< with a gyro, on top of the gyro's own noise
    double free_turn_noise_deg = 25.0;   ///< without a gyro
    double velocity_noise = 2.0;         ///< linear filter, for each axis, in turns and at changing speed
    double steady_velocity_noise = 0.2;  ///< linear filter, on straight stretches

    double offset_sd_deg_s = 5.0;  ///< what is known about the gyro offset at the start

    // Assumed sensor noise. Without a value the filter knows the true one.
    std::optional<double> gps_noise_m;
    std::optional<double> gyro_noise_deg_s;
    std::optional<double> range_noise_m;
    std::optional<double> bearing_noise_deg;

    bool starts_backwards = false;  ///< direction of travel assumed when the fixes alone decide about the heading

    // A known start. Without these standard deviations the filter finds its start itself.
    struct StartDeviation {
        double position_m = 0.0;
        double heading_deg = 0.0;
        double speed = 0.0;
    };
    std::optional<StartDeviation> start_sd;
    std::optional<Pose> start_pose;  ///< without it: the true start with random errors of the size of start_sd
};

struct Order {
    enum class Kind { go_to, hold, turn, stop };
    Kind kind = Kind::stop;
    double x = 0.0;
    double y = 0.0;
    double heading_deg = 0.0;
    double speed = 0.0;
    double seconds = 0.0;
    std::size_t line = 0;  ///< where it stands in the file
};

struct Scenario {
    std::string name = "unnamed";
    double duration_s = 60.0;
    double step_s = 0.1;
    VehicleSettings vehicle;
    std::optional<GpsSettings> gps;  // a sensor that is not set is switched off
    std::optional<GyroSettings> gyro;
    std::optional<BeaconSettings> beacons;
    FilterSettings filter;
    std::vector<Order> course;

    /// Length of the run, computed once from duration and step.
    long long steps() const;
};

// Limits that keep a scenario file from exhausting the machine.
constexpr std::size_t max_file_bytes = 1024 * 1024;
constexpr std::size_t max_beacons = 10'000;
constexpr std::size_t max_orders = 10'000;
constexpr std::size_t max_outages = 1'000;
constexpr double max_steps = 10e6;
constexpr double max_rate_hz = 1'000.0;
constexpr double max_measurements_per_step = 1e6;  ///< all sensors together; a step keeps them in memory
constexpr double max_false_detections = 100.0;
constexpr double min_positive = 1e-6;  ///< smallest value where 0 is not allowed; squares of much smaller ones vanish
constexpr double max_size = 1e6;  ///< largest coordinate, distance, speed or time in a file

/// A mistake in a scenario. The message contains file, line and reason.
struct ScenarioError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// `source` is the name for messages, usually the file name.
Scenario parse_scenario(std::string_view text, const std::string& source);

/// The checks that concern the scenario as a whole: number of steps, speeds, a complete start. parse_scenario() does
/// this itself; a program that changes a scenario afterwards should call it again. Throws ScenarioError.
void check_scenario(const Scenario& scenario, const std::string& source);

struct BuiltinScenario {
    std::string name;  ///< short, for the command line
    std::string text;  ///< in the format of scenario files
};

/// In the order of the number keys 1 ... 9, 0 of the viewer.
const std::vector<BuiltinScenario>& builtin_scenarios();

}  // namespace kfs
