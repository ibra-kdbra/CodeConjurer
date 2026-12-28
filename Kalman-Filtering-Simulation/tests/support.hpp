#pragma once

#include <gtest/gtest.h>

#include <functional>
#include <ostream>
#include <string>
#include <vector>

#include "kfs/simulation.hpp"

namespace kfs::test {

/// The built-in scenario of this name.
Scenario builtin(const std::string& name);

/// Runs a scenario to its end. `watch` is called after every step.
Statistics run(const Scenario& scenario, const RunOptions& options,
               const std::function<void(const Simulation&)>& watch = {});

/// Averages over seeds 1 ... `seeds`; errors count from 30 s on.
struct Average {
    double position = 0.0;  ///< RMSE in m
    double largest = 0.0;   ///< m, over all runs
    double heading = 0.0;   ///< RMSE in degrees
    double speed = 0.0;     ///< RMSE in m/s
    double offset = 0.0;    ///< largest error at the end in deg/s
    double nees = 0.0;
    double gps_nis = 0.0;
    double beacon_nis = 0.0;
    double wrong_beacons = 0.0;  ///< part of the used detections
};
Average average(const Scenario& scenario, FilterKind filter, int seeds, bool gate = true);

inline std::string name_of_parameter(const testing::TestParamInfo<FilterKind>& info) { return name_of(info.param); }

}  // namespace kfs::test

namespace kfs {
/// For the names of parametrised tests.
inline void PrintTo(FilterKind kind, std::ostream* out) { *out << name_of(kind); }
}  // namespace kfs
