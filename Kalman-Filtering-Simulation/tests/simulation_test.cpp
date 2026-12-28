#include "kfs/simulation.hpp"

#include <gtest/gtest.h>

#include <cmath>

#include "kfs/angle.hpp"
#include "support.hpp"

using namespace kfs;
using namespace kfs::test;

namespace {

TEST(Simulation, NumberOfStepsAndTimesAreExact) {
    Simulation simulation(builtin("straight"), {});
    int steps = 0;
    while (!simulation.finished()) {
        simulation.step();
        EXPECT_DOUBLE_EQ(simulation.now().time, 0.1 * ++steps);
    }
    EXPECT_EQ(steps, 1200);
    EXPECT_DOUBLE_EQ(simulation.now().time, 120.0);
    simulation.step();  // after the end nothing happens any more
    EXPECT_EQ(simulation.steps_done(), 1200);
    // 6 m/s for 120 s along 35 degrees.
    EXPECT_NEAR(simulation.now().truth.x, 720 * std::cos(to_radians(35)), 1e-6);
    EXPECT_NEAR(simulation.now().truth.y, 720 * std::sin(to_radians(35)), 1e-6);
}

TEST(Simulation, EverySampleArrivesExactlyOnce) {
    const Scenario s = parse_scenario("[scenario]\nduration_s = 100\nstep_s = 0.1\n[vehicle]\nstart = 0 0 0 5\n"
                                      "[gps]\nrate_hz = 3\n[gyro]\nrate_hz = 12.5\n[beacons]\nrate_hz = 0.7\nat = 0 20\n"
                                      "[course]\nhold 100 0.1\n", "test");
    double last = -1.0;
    std::size_t gyro = 0, gps = 0;
    const Statistics result = run(s, {}, [&](const Simulation& simulation) {
        for (const MeasurementRecord& m : simulation.measurements()) {
            EXPECT_GE(m.time, last) << "in the order of time";
            last = m.time;
            EXPECT_LE(m.time, simulation.now().time + 1e-9);
            EXPECT_GT(m.time, simulation.now().time - 0.1 - 1e-9);
            if (m.sensor == Sensor::gyro) {
                EXPECT_DOUBLE_EQ(m.time, static_cast<double>(++gyro) / 12.5);
            }
            if (m.sensor == Sensor::gps) {
                EXPECT_DOUBLE_EQ(m.time, static_cast<double>(gps++) / 3.0);
            }
        }
    });
    EXPECT_EQ(result.gyro.taken, 1250u);
    EXPECT_EQ(result.gps.taken, 301u);
    EXPECT_EQ(result.scanner.taken, 71u);
}

TEST(Simulation, SamplesShowTheVehicleAtTheirOwnTime) {
    // Without noise, a fix between two steps has to lie exactly on the way.
    Scenario s = parse_scenario("[scenario]\nduration_s = 20\nstep_s = 1\n[vehicle]\nstart = 0 0 90 4\n"
                                "[gps]\nrate_hz = 0.9\nnoise_m = 0\n[course]\nhold 30 4\n", "test");
    run(s, {}, [&](const Simulation& simulation) {
        for (const MeasurementRecord& m : simulation.measurements()) EXPECT_NEAR(m.second, 4 * m.time, 1e-9);
    });
}

TEST(Simulation, TheSameSeedGivesTheSameRun) {
    const Scenario s = builtin("hard-anonymous");
    const auto last_state = [&](std::uint64_t seed) {
        RunOptions options;
        options.seed = seed;
        Simulation simulation(s, options);
        for (int i = 0; i < 600; ++i) simulation.step();
        return simulation.now();
    };
    const StepRecord a = last_state(5), b = last_state(5), c = last_state(6);
    EXPECT_EQ(a.estimate->x, b.estimate->x);
    EXPECT_EQ(*a.nees, *b.nees);
    EXPECT_NE(a.estimate->x, c.estimate->x);
    EXPECT_EQ(a.truth.x, c.truth.x) << "chance decides about the sensors, not about the course";
}

TEST(Simulation, CountsAddUp) {
    RunOptions options;
    options.seed = 2;
    const Statistics s = run(builtin("hard-anonymous"), options);
    for (const SensorCounts* c : {&s.gps, &s.gyro, &s.scanner}) {
        EXPECT_EQ(c->taken, c->used + c->starting + c->rejected + c->unassigned + c->unknown + c->too_close + c->ignored);
        EXPECT_GT(c->used, c->taken / 2);
    }
    EXPECT_GT(s.gps.faulty, 0u);
    EXPECT_EQ(s.gps.faulty_used, 0u);
    EXPECT_GE(s.gps.rejected, s.gps.faulty - 1) << "one fault may come before the start";
    EXPECT_GT(s.scanner.faulty, 0u);
    EXPECT_GT(s.scanner.unassigned, 0u);
}

TEST(Simulation, UnknownBeaconNumbersAreCounted) {
    const Statistics s = run(builtin("hard"), {});
    EXPECT_GT(s.scanner.unknown, 0u);
    EXPECT_EQ(s.wrong_beacons, 0u);
}

TEST(Simulation, StatisticsLeaveOutTheTimeWithoutAnEstimate) {
    const Statistics all = run(builtin("stop-and-go"), {});
    ASSERT_TRUE(all.first_estimate_time);
    EXPECT_GT(*all.first_estimate_time, 3.0) << "the vehicle stands still for 3 s";
    EXPECT_EQ(all.steps_with_estimate, all.steps - static_cast<std::size_t>(std::llround(*all.first_estimate_time * 10)) + 1);
    RunOptions late;
    late.statistics_from = 1e6;
    const Statistics none = run(builtin("straight"), late);
    EXPECT_EQ(none.steps_with_estimate, 0u);
    EXPECT_FALSE(none.position_rmse());
}

TEST(Simulation, AKnownStartIsUsedFromTheFirstMoment) {
    Scenario s = builtin("straight");
    s.filter.start_sd = FilterSettings::StartDeviation{2.0, 3.0, 0.5};
    Mean square_x, square_heading;
    for (std::uint64_t seed = 1; seed <= 400; ++seed) {
        RunOptions options;
        options.seed = seed;
        const Simulation simulation(s, options);
        ASSERT_TRUE(simulation.now().estimate);
        const double heading = *simulation.now().estimate->heading - to_radians(35);
        square_x.add(simulation.now().estimate->x * simulation.now().estimate->x);
        square_heading.add(heading * heading);
        EXPECT_DOUBLE_EQ(simulation.now().estimate->sd_x, 2.0);
    }
    EXPECT_NEAR(*square_x.root(), 2.0, 0.2) << "random errors of the size that the filter is told";
    EXPECT_NEAR(to_degrees(*square_heading.root()), 3.0, 0.3);

    s.filter.start_pose = Pose{100, 50, 90, 3};
    EXPECT_EQ(Simulation(s, {}).now().estimate->x, 100);
}

TEST(Simulation, WarnsAboutWhatDoesNotWork) {
    RunOptions linear;
    linear.filter = FilterKind::linear;
    ASSERT_EQ(Simulation(builtin("hard"), linear).warnings().size(), 1u);
    EXPECT_NE(Simulation(builtin("hard"), linear).warnings()[0].find("ignores the gyro and the beacons"), std::string::npos);
    EXPECT_TRUE(Simulation(builtin("hard"), {}).warnings().empty());
    EXPECT_FALSE(Simulation(parse_scenario("[gyro]\n", "x"), {}).warnings().empty()) << "no position at all";

    Simulation circling(parse_scenario("[scenario]\nduration_s = 40\n[vehicle]\nstart = 0 0 0 6\n[gps]\n[course]\n"
                                       "goto 0 3 6\n", "x"), {});
    while (!circling.finished()) circling.step();
    ASSERT_EQ(circling.warnings().size(), 1u);
    EXPECT_NE(circling.warnings()[0].find("line 7"), std::string::npos) << circling.warnings()[0];
    EXPECT_EQ(circling.now().truth.speed, 0.0);
}

TEST(Statistics, MatchAHandCalculation) {
    Statistics s;
    Estimate e;
    e.x = 3;
    e.y = 0;
    e.speed = 2;
    e.heading = to_radians(-179);
    e.position_covariance << 9, 0, 0, 4;
    Truth truth;
    truth.heading = to_radians(179);
    truth.speed = 1;
    s.add(e, truth, 6);
    e.x = 0;
    e.y = 4;
    s.add(e, truth, 8);
    EXPECT_DOUBLE_EQ(*s.position_rmse(), std::sqrt((9 + 16) / 2.0));
    EXPECT_NEAR(to_degrees(*s.square_heading.root()), 2.0, 1e-9) << "two degrees across the wrap, not 358";
    EXPECT_DOUBLE_EQ(*s.square_speed.root(), 1.0);
    EXPECT_DOUBLE_EQ(*s.nees.value(), 7.0);
    EXPECT_DOUBLE_EQ(*s.position_nees.value(), (1 + 4) / 2.0);
    EXPECT_DOUBLE_EQ(s.largest_position_error, 4.0);
}

TEST(Statistics, ChiSquareQuantiles) {
    // Table values: 95 % two-sided for 200, 250 and 100 degrees of freedom.
    EXPECT_NEAR(chi_square_quantile(200, -1.959964), 162.728, 0.05);
    EXPECT_NEAR(chi_square_quantile(200, 1.959964), 241.058, 0.05);
    EXPECT_NEAR(chi_square_quantile(250, 1.959964), 295.689, 0.05);
    EXPECT_NEAR(chi_square_quantile(100, -1.959964), 74.222, 0.05);
}

}  // namespace
