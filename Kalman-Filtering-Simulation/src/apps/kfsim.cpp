#include <algorithm>
#include <array>
#include <iostream>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "arguments.hpp"
#include "kfs/angle.hpp"
#include "output.hpp"
#include "version.hpp"

namespace {

using namespace kfs;
using namespace kfs::apps;

constexpr std::uint64_t most_runs = 10'000;

void print_help() {
    std::cout << "Usage: kfsim COMMAND [options]\n"
                 "Simulates a vehicle with GPS, a gyro and a beacon scanner, and a Kalman filter that estimates its\n"
                 "position, heading and speed from the measurements.\n\n"
                 "Commands:\n"
                 "  run          one run with a report\n"
                 "  compare      all filters side by side, averaged over several seeds\n"
                 "  check        does the filter judge its own errors correctly? Statistics over many seeds\n"
                 "  list         the built-in scenarios\n"
                 "  show NAME    a built-in scenario as text, a good start for an own file\n\n"
                 "Options of run, compare and check (compare always takes all filters):\n"
              << RunArguments::help()
              << "  --from S                 count errors from this time on, default 0\n"
                 "  --runs N                 compare and check: number of seeds, default 5 and 50, at most 10000\n"
                 "Options of run:\n"
                 "  --csv FILE|-             truth, estimate and claimed errors, one row per step\n"
                 "  --measurements FILE|-    every measurement and what the filter did with it\n"
                 "  --quiet                  no report\n"
                 "'-' means standard output; the report then goes to standard error.\n\n"
                 "  kfsim --help, kfsim --version\n"
                 "Exit status: 0 success, 1 the run failed, 2 wrong usage or bad scenario.\n";
}

/// Prints each warning once, even if several runs give the same one.
class Warnings {
public:
    void print(const Simulation& simulation) {
        for (const std::string& warning : simulation.warnings()) {
            if (printed_.insert(warning).second) std::cerr << "kfsim: warning: " << warning << '\n';
        }
    }

private:
    std::set<std::string> printed_;
};

void finish(std::ostream& out) {
    if (!out.flush()) throw std::runtime_error("cannot write the report");
}

/// Options that all three simulating commands share.
struct Common {
    RunArguments run;
    double from = 0.0;

    bool take(const std::string& option, Arguments& arguments) {
        if (run.take(option, arguments)) return true;
        if (option != "--from") return false;
        from = parse_number(option, arguments.value(), 0, max_size);
        return true;
    }
    RunOptions options() const {
        RunOptions options = run.options();
        options.statistics_from = from;
        return options;
    }
};

int run(Arguments arguments) {
    Common common;
    std::optional<std::string> csv_name;
    std::optional<std::string> measurements_name;
    bool quiet = false;
    while (const std::optional<std::string> option = arguments.next()) {
        if (common.take(*option, arguments)) continue;
        if (*option == "--csv") {
            csv_name = arguments.value();
        } else if (*option == "--measurements") {
            measurements_name = arguments.value();
        } else if (*option == "--quiet") {
            quiet = true;
        } else {
            throw UsageError("unknown option " + in_quotes(*option) + " of run");
        }
    }
    if (csv_name) common.run.check_output("--csv", *csv_name);
    if (measurements_name) common.run.check_output("--measurements", *measurements_name);
    if (csv_name && measurements_name && same_file(*csv_name, *measurements_name)) {
        throw UsageError("--csv and --measurements cannot both go to " + in_quotes(*csv_name));
    }
    Simulation simulation(common.run.scenario(), common.options());
    std::optional<OutputFile> csv;
    std::optional<OutputFile> measurements;
    if (csv_name) write_step_header(csv.emplace(*csv_name).stream());
    if (measurements_name) write_measurement_header(measurements.emplace(*measurements_name).stream());

    while (!simulation.finished()) {
        simulation.step();
        if (csv) {
            write_step(csv->stream(), simulation.now());
            csv->check();
        }
        if (measurements) {
            for (const MeasurementRecord& m : simulation.measurements()) write_measurement(measurements->stream(), m);
            measurements->check();
        }
    }
    if (csv) csv->finish();
    if (measurements) measurements->finish();
    Warnings().print(simulation);
    if (!quiet) {
        std::ostream& out = csv_name == "-" || measurements_name == "-" ? std::cerr : std::cout;
        write_report(out, simulation);
        finish(out);
    }
    return exit_ok;
}

std::uint64_t seed_of_run(const RunOptions& options, std::uint64_t run) { return options.seed + run; }

int compare(Arguments arguments) {
    Common common;
    std::uint64_t runs = 5;
    while (const std::optional<std::string> option = arguments.next()) {
        if (*option == "--filter") throw UsageError("compare always runs all filters");
        if (common.take(*option, arguments)) continue;
        if (*option != "--runs") throw UsageError("unknown option " + in_quotes(*option) + " of compare");
        runs = parse_integer(*option, arguments.value(), 1, most_runs);
    }
    const Scenario scenario = common.run.scenario();
    RunOptions options = common.options();
    std::ostringstream table;  // printed at the end, so that warnings do not end up inside it
    table << "scenario  " << scenario.name << "\nseeds     " << std::to_string(options.seed) << " and the following, "
          << std::to_string(runs) << " in all\n\n"
          << "            position error, m   heading     speed   gyro offset      NEES        GPS fixes    wrong\n"
          << "filter      RMSE    largest      deg         m/s   at end, deg/s  (expected)  used refused   beacons\n";
    Warnings warnings;
    for (const FilterKind kind : all_filters) {
        options.filter = kind;
        Mean square_position, square_heading, square_speed, square_offset, nees;
        double largest = 0.0;
        std::size_t gps_used = 0, gps_rejected = 0, wrong = 0, beacons_used = 0;
        int components = 0;
        for (std::uint64_t i = 0; i < runs; ++i) {
            options.seed = seed_of_run(common.options(), i);
            Simulation simulation(scenario, options);
            while (!simulation.finished()) simulation.step();
            warnings.print(simulation);
            const Statistics& s = simulation.statistics();
            components = simulation.components();
            if (const auto rmse = s.position_rmse()) square_position.add(*rmse * *rmse);
            if (const auto value = s.square_heading.value()) square_heading.add(*value);
            if (const auto value = s.square_speed.value()) square_speed.add(*value);
            if (s.final_offset_error) square_offset.add(*s.final_offset_error * *s.final_offset_error);
            if (const auto value = s.nees.value()) nees.add(*value);
            largest = std::max(largest, s.largest_position_error);
            gps_used += s.gps.used;
            gps_rejected += s.gps.rejected;
            wrong += s.wrong_beacons;
            beacons_used += s.scanner.used;
        }
        const auto degrees = [](std::optional<double> radians) {
            return radians ? std::optional<double>(to_degrees(*radians)) : std::nullopt;
        };
        const std::optional<double> wrong_percent =
            beacons_used > 0 ? std::optional<double>(100.0 * static_cast<double>(wrong) / static_cast<double>(beacons_used))
                             : std::nullopt;
        table << left(name_of(kind), 8) << right(rounded_text(square_position.root(), 2), 8)
              << right(square_position.count() > 0 ? rounded_text(largest, 2) : "-", 11)
              << right(rounded_text(degrees(square_heading.root()), 2), 9)
              << right(rounded_text(square_speed.root(), 2), 12)
              << right(rounded_text(degrees(square_offset.root()), 3), 16)
              << right(rounded_text(nees.value(), 2) + " (" + std::to_string(components) + ")", 12)
              << right(std::to_string(gps_used), 6) << right(std::to_string(gps_rejected), 8)
              << right(wrong_percent ? rounded_text(wrong_percent, 3) + " %" : "-", 10) << '\n';
    }
    std::cout << table.str();
    finish(std::cout);
    return exit_ok;
}

int check(Arguments arguments) {
    Common common;
    std::uint64_t runs = 50;
    while (const std::optional<std::string> option = arguments.next()) {
        if (common.take(*option, arguments)) continue;
        if (*option != "--runs") throw UsageError("unknown option " + in_quotes(*option) + " of check");
        runs = parse_integer(*option, arguments.value(), 1, most_runs);
    }
    const Scenario scenario = common.run.scenario();
    RunOptions options = common.options();

    struct AtStep {
        double state_sum = 0.0;
        double position_sum = 0.0;
        std::uint64_t runs = 0;
    };
    std::vector<AtStep> steps(static_cast<std::size_t>(scenario.steps()));
    Mean gps_nis, beacon_nis;
    Warnings warnings;
    int components = 0;
    for (std::uint64_t i = 0; i < runs; ++i) {
        options.seed = seed_of_run(common.options(), i);
        Simulation simulation(scenario, options);
        components = simulation.components();
        for (AtStep& at : steps) {
            simulation.step();
            const StepRecord& now = simulation.now();
            if (!now.nees || now.time < common.from) continue;
            const double dx = now.estimate->x - now.truth.x;
            const double dy = now.estimate->y - now.truth.y;
            const Eigen::Matrix2d& p = now.estimate->position_covariance;
            at.state_sum += *now.nees;
            at.position_sum += (p(1, 1) * dx * dx - 2.0 * p(0, 1) * dx * dy + p(0, 0) * dy * dy) /
                               (p(0, 0) * p(1, 1) - p(0, 1) * p(0, 1));
            ++at.runs;
        }
        warnings.print(simulation);
        if (const auto value = simulation.statistics().gps.nis.value()) gps_nis.add(*value);
        if (const auto value = simulation.statistics().scanner.nis.value()) beacon_nis.add(*value);
    }

    // At one moment the sum over independent runs follows a chi-square distribution if the filter is consistent.
    const double freedom = static_cast<double>(runs);
    const auto band = [&](int size) {
        return std::array<double, 2>{chi_square_quantile(freedom * size, -1.959964) / freedom,
                                     chi_square_quantile(freedom * size, 1.959964) / freedom};
    };
    const std::array<double, 2> state_band = band(components);
    const std::array<double, 2> position_band = band(2);
    Mean state, position;
    std::size_t complete = 0, state_inside = 0, position_inside = 0;
    for (const AtStep& at : steps) {
        if (at.runs < runs) continue;  // some run had no estimate yet
        ++complete;
        const double state_mean = at.state_sum / freedom;
        const double position_mean = at.position_sum / freedom;
        state.add(state_mean);
        position.add(position_mean);
        if (state_mean >= state_band[0] && state_mean <= state_band[1]) ++state_inside;
        if (position_mean >= position_band[0] && position_mean <= position_band[1]) ++position_inside;
    }
    const auto line = [&](const char* name, const Mean& mean, int expected, const std::array<double, 2>* limits,
                          std::size_t inside) {
        std::cout << left(name, 24) << right(rounded_text(mean.value(), 2), 8) << right(std::to_string(expected), 10);
        if (limits != nullptr && complete > 0) {
            std::cout << right(rounded_text((*limits)[0], 2), 9) << " to " << rounded_text((*limits)[1], 2)
                      << right(rounded_text(100.0 * static_cast<double>(inside) / static_cast<double>(complete), 1), 11)
                      << " %";
        }
        std::cout << '\n';
    };
    std::cout << "scenario  " << scenario.name << "\nfilter    " << name_of(options.filter) << "\nseeds     "
              << std::to_string(common.options().seed) << " and the following, " << std::to_string(runs)
              << " in all; " << std::to_string(complete) << " of " << std::to_string(steps.size())
              << " steps have an estimate in all runs\n\n"
              << "                         average  expected      95 % band  steps inside\n";
    line("NEES, whole state", state, components, &state_band, state_inside);
    line("NEES, position", position, 2, &position_band, position_inside);
    if (scenario.gps) line("NIS, GPS", gps_nis, 2, nullptr, 0);
    if (scenario.beacons && options.filter != FilterKind::linear) line("NIS, beacons", beacon_nis, 2, nullptr, 0);
    std::cout << "\nBelow the expected value: the filter is more careful than necessary. Above: too sure of itself.\n";
    finish(std::cout);
    return exit_ok;
}

int list(Arguments arguments) {
    if (const auto option = arguments.next()) throw UsageError("unknown option " + in_quotes(*option) + " of list");
    for (const BuiltinScenario& builtin : builtin_scenarios()) {
        std::cout << left(builtin.name, 22) << parse_scenario(builtin.text, builtin.name).name << '\n';
    }
    finish(std::cout);
    return exit_ok;
}

int show(const std::vector<std::string>& words) {
    if (words.size() != 1) throw UsageError("show needs the name of one built-in scenario");
    for (const BuiltinScenario& builtin : builtin_scenarios()) {
        if (builtin.name != words[0]) continue;
        std::cout << builtin.text;
        finish(std::cout);
        return exit_ok;
    }
    throw UsageError("there is no built-in scenario " + in_quotes(words[0]) + ", see 'kfsim list'");
}

int dispatch(std::vector<std::string> words) {
    if (words.empty()) throw UsageError("a command is missing");
    const std::string command = words.front();
    words.erase(words.begin());
    const bool wants_help = command == "help" || std::count(words.begin(), words.end(), "--help") > 0;
    if (command == "--help" || wants_help) {
        print_help();
        finish(std::cout);
        return exit_ok;
    }
    if (command == "--version") {
        std::cout << "kfsim " << version << '\n';
        return exit_ok;
    }
    if (command == "run") return run(Arguments(std::move(words)));
    if (command == "compare") return compare(Arguments(std::move(words)));
    if (command == "check") return check(Arguments(std::move(words)));
    if (command == "list") return list(Arguments(std::move(words)));
    if (command == "show") return show(words);
    throw UsageError("unknown command " + in_quotes(command));
}

}  // namespace

int main(int argc, char** argv) { return run_program("kfsim", dispatch, argc, argv); }
