#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kfs/filter.hpp"
#include "kfs/scenario.hpp"
#include "kfs/statistics.hpp"
#include "kfs/vehicle.hpp"

namespace kfs {

struct RunOptions {
    FilterKind filter = FilterKind::extended;
    std::uint64_t seed = 1;
    bool gate = true;             ///< false: believe every measurement
    double statistics_from = 0.0; ///< seconds; earlier errors do not count
};

enum class Sensor { gyro, gps, scanner };

/// One measurement and what became of it.
struct MeasurementRecord {
    double time = 0.0;
    Sensor sensor = Sensor::gyro;
    double first = 0.0;   ///< turn rate, x, or range
    double second = 0.0;  ///< nothing, y, or bearing
    bool faulty = false;
    std::size_t true_beacon = 0;  ///< 0 for a false detection
    Judgement judgement;
};

/// The end of one simulation step.
struct StepRecord {
    double time = 0.0;
    VehicleState truth;
    double gyro_offset = 0.0;  ///< the true one, rad/s
    std::optional<Estimate> estimate;
    std::optional<double> nees;
};

/// The configuration that a filter gets for a scenario. `start` is filled in only if the scenario gives a known start.
FilterConfig filter_config(const Scenario& scenario, const RunOptions& options);

/// One run of a scenario: the vehicle follows its course, the sensors observe it, and a filter estimates its state from
/// the measurements alone. The same scenario and options always give the same run.
class Simulation {
public:
    Simulation(const Scenario& scenario, const RunOptions& options);
    ~Simulation();
    Simulation(Simulation&&) noexcept;
    Simulation& operator=(Simulation&&) noexcept;

    bool finished() const;

    /// One step. Throws FilterError if the filter breaks down.
    void step();

    const StepRecord& now() const;                               ///< before the first step: the start
    const std::vector<MeasurementRecord>& measurements() const;  ///< of the last step
    const Statistics& statistics() const;
    const std::vector<std::string>& warnings() const;

    const Scenario& scenario() const;
    const RunOptions& options() const;
    const std::vector<Beacon>& beacons() const;  ///< fixed and random ones, number n is entry n - 1
    int components() const;                      ///< expected value of the NEES
    long long steps_done() const;

    /// Puts the true vehicle somewhere else at once, as if somebody had carried it away.
    void displace(double dx, double dy);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace kfs
