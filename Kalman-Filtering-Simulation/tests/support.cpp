#include "support.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "kfs/angle.hpp"

namespace kfs::test {

Scenario builtin(const std::string& name) {
    for (const BuiltinScenario& scenario : builtin_scenarios()) {
        if (scenario.name == name) return parse_scenario(scenario.text, name);
    }
    throw std::runtime_error("no built-in scenario " + name);
}

Statistics run(const Scenario& scenario, const RunOptions& options,
               const std::function<void(const Simulation&)>& watch) {
    Simulation simulation(scenario, options);
    while (!simulation.finished()) {
        simulation.step();
        if (watch) watch(simulation);
    }
    return simulation.statistics();
}

Average average(const Scenario& scenario, FilterKind filter, int seeds, bool gate) {
    Mean position, heading, speed, nees, gps_nis, beacon_nis;
    Average result;
    std::size_t wrong = 0;
    std::size_t used = 0;
    for (int seed = 1; seed <= seeds; ++seed) {
        RunOptions options;
        options.filter = filter;
        options.seed = static_cast<std::uint64_t>(seed);
        options.gate = gate;
        options.statistics_from = 30.0;
        const Statistics s = run(scenario, options);
        const double rmse = s.position_rmse().value_or(1e9);
        position.add(rmse * rmse);
        heading.add(s.square_heading.value().value_or(1e9));
        speed.add(s.square_speed.value().value_or(1e9));
        nees.add(s.nees.value().value_or(1e9));
        if (const auto nis = s.gps.nis.value()) gps_nis.add(*nis);
        if (const auto nis = s.scanner.nis.value()) beacon_nis.add(*nis);
        result.largest = std::max(result.largest, s.largest_position_error);
        result.offset = std::max(result.offset, to_degrees(std::abs(s.final_offset_error.value_or(0.0))));
        wrong += s.wrong_beacons;
        used += s.scanner.used;
    }
    result.position = *position.root();
    result.heading = to_degrees(*heading.root());
    result.speed = *speed.root();
    result.nees = *nees.value();
    result.gps_nis = gps_nis.value().value_or(0.0);
    result.beacon_nis = beacon_nis.value().value_or(0.0);
    result.wrong_beacons = used > 0 ? static_cast<double>(wrong) / static_cast<double>(used) : 0.0;
    return result;
}

}  // namespace kfs::test
