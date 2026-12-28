// Whole runs, judged by the errors against the truth. Errors count from 30 s on; the figures are averages over seeds.

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "kfs/angle.hpp"
#include "support.hpp"

using namespace kfs;
using namespace kfs::test;

namespace {

#ifdef KFS_SANITIZED
constexpr int seeds = 5;  // sanitizers are slow
constexpr int many_seeds = 5;
#else
constexpr int seeds = 10;
constexpr int many_seeds = 20;
#endif

// --- Linear filter -----------------------------------------------------------------------------------------------------

TEST(LinearAccuracy, StraightCourse) {
    for (const char* name : {"straight", "far-start"}) {
        const Average a = average(builtin(name), FilterKind::linear, seeds);
        EXPECT_LE(a.position, 3.0) << name;
        EXPECT_LE(a.speed, 0.8) << name;
        EXPECT_LE(a.heading, 10.0) << name;
    }
}

TEST(LinearAccuracy, TurningCourseWithoutFalseCertainty) {
    for (const char* name : {"turns", "stop-and-go"}) {
        const Average a = average(builtin(name), FilterKind::linear, seeds);
        EXPECT_LE(a.position, 6.0) << name;
        EXPECT_LE(a.largest, 30.0) << name;
        EXPECT_GT(a.nees, 4 * 0.3) << name;
        EXPECT_LT(a.nees, 4 * 2.0) << name;
    }
}

TEST(LinearAccuracy, HeadingIsTheDirectionOfTravel) {
    Scenario s = builtin("straight");
    s.vehicle.start.speed = s.course[0].speed = -6;  // in reverse, so it moves the other way
    RunOptions options;
    options.filter = FilterKind::linear;
    options.statistics_from = 30;
    EXPECT_NEAR(to_degrees(*run(s, options).square_heading.root()), 180.0, 10.0);
}

// --- Extended and unscented filter ---------------------------------------------------------------------------------------

class PoseAccuracy : public testing::TestWithParam<FilterKind> {};
INSTANTIATE_TEST_SUITE_P(Both, PoseAccuracy, testing::Values(FilterKind::extended, FilterKind::unscented),
                         name_of_parameter);

void expect_good_without_beacons(const Average& a) {
    EXPECT_LE(a.position, 4.5);
    EXPECT_LE(a.heading, 5.0);
    EXPECT_LE(a.speed, 2.5);
    EXPECT_LE(a.offset, 0.1);
}

TEST_P(PoseAccuracy, GpsAndGyro) {
    for (const char* name : {"straight", "far-start", "turns", "stop-and-go"}) {
        SCOPED_TRACE(name);
        expect_good_without_beacons(average(builtin(name), GetParam(), seeds));
    }
}

TEST_P(PoseAccuracy, ALargeGyroOffsetIsFoundAndRemoved) {
    for (const double offset : {-3.0, 6.0}) {
        SCOPED_TRACE(offset);
        Scenario s = builtin("turns");
        s.gyro->offset_deg_s = offset;
        expect_good_without_beacons(average(s, GetParam(), seeds));
    }
}

TEST_P(PoseAccuracy, BeaconsMakeItMuchBetterAndTheClaimsStayHonest) {
    for (const char* name : {"straight-beacons", "far-start-beacons", "turns-beacons", "stop-and-go-beacons"}) {
        const Average a = average(builtin(name), GetParam(), seeds);
        EXPECT_LE(a.position, 0.5) << name;
        EXPECT_LE(a.heading, 0.5) << name;
        EXPECT_GT(a.nees, 5 * 0.3) << name;
        EXPECT_LT(a.nees, 5 * 2.0) << name;
        EXPECT_NEAR(a.gps_nis, 2.0, 0.3) << name;
        EXPECT_NEAR(a.beacon_nis, 2.0, 0.3) << name;
    }
}

TEST_P(PoseAccuracy, DifficultCourseWithKnownBeacons) {
    const Average a = average(builtin("hard"), GetParam(), seeds);
    EXPECT_LE(a.position, 0.5);
    EXPECT_LE(a.largest, 2.0);
    EXPECT_LE(a.heading, 0.5);
    EXPECT_EQ(a.wrong_beacons, 0.0);
    EXPECT_GT(a.nees, 5 * 0.3);
    EXPECT_LT(a.nees, 5 * 2.0);
}

TEST_P(PoseAccuracy, DifficultCourseWithAnonymousBeacons) {
    const Average a = average(builtin("hard-anonymous"), GetParam(), seeds);
    EXPECT_LE(a.position, 0.5);
    EXPECT_LE(a.largest, 2.0);
    EXPECT_LE(a.heading, 0.5);
    EXPECT_LE(a.wrong_beacons, 0.005);
}

TEST_P(PoseAccuracy, BeaconsAloneAreEnough) {
    Scenario s = builtin("turns-beacons");
    s.gps.reset();
    const Average a = average(s, GetParam(), seeds);
    EXPECT_LE(a.position, 0.5);
    s.gyro.reset();
    EXPECT_LE(average(s, GetParam(), seeds).position, 0.7);
}

// --- Easy to get wrong ------------------------------------------------------------------------------------------------

TEST_P(PoseAccuracy, GyroRateAndStepLengthDoNotMatter) {
    const Scenario s = builtin("turns");
    const Average normal = average(s, GetParam(), many_seeds);
    Scenario slow_gyro = s;
    slow_gyro.gyro->rate_hz = 5;
    Scenario odd_gyro = s;
    odd_gyro.gyro->rate_hz = 7.3;  // fits neither the step nor the GPS
    Scenario half_step = s;
    half_step.step_s = 0.05;
    for (const Scenario& changed : {slow_gyro, odd_gyro, half_step}) {
        const Average a = average(changed, GetParam(), many_seeds);
        EXPECT_NEAR(a.position, normal.position, 0.2 * normal.position);
        EXPECT_NEAR(a.speed, normal.speed, 0.2 * normal.speed);
        EXPECT_LT(a.speed, 1.5) << "a vehicle that drives 5 m/s";
    }
}

TEST_P(PoseAccuracy, WithoutAGyroTheEstimateMovesOnBetweenTheFixes) {
    Scenario s = builtin("straight");
    s.gyro.reset();
    const Average a = average(s, GetParam(), seeds);
    EXPECT_LE(a.position, 4.5);
    EXPECT_LE(a.speed, 1.5);
    RunOptions options;
    options.filter = GetParam();
    std::optional<Estimate> last;
    int standing = 0;
    run(s, options, [&](const Simulation& simulation) {
        const auto& now = simulation.now();
        if (now.estimate && last && std::hypot(now.estimate->x - last->x, now.estimate->y - last->y) < 0.1) ++standing;
        last = now.estimate;
    });
    EXPECT_LT(standing, 20) << "in 1200 steps of 0.6 m each";
}

TEST_P(PoseAccuracy, FaultyFixesDoLittleHarm) {
    for (const FaultKind kind : {FaultKind::jump, FaultKind::origin}) {
        Scenario s = builtin("far-start");
        s.gps->fault_probability = 0.05;
        s.gps->fault_kind = kind;
        s.gps->fault_size_m = 80;
        const Average good = average(builtin("far-start"), GetParam(), seeds);
        const Average with_gate = average(s, GetParam(), seeds);
        EXPECT_LE(with_gate.position, 1.3 * good.position);
        const Average without_gate = average(s, GetParam(), seeds, false);
        EXPECT_GE(without_gate.position, 3 * with_gate.position) << "--no-gate shows the damage";
    }
}

TEST_P(PoseAccuracy, AnOutageRegionWithFaultyFixesIsSurvivedWithBeacons) {
    Scenario s = builtin("hard");
    s.gps->outage_is_silent = false;
    s.gps->fault_kind = FaultKind::origin;
    const Average a = average(s, GetParam(), seeds);
    EXPECT_LE(a.position, 0.5);
    EXPECT_LE(a.largest, 3.0);
}

/// Every seed has to find the right direction, wherever the vehicle starts.
TEST(FarStart, HeadingIsNeverTheOppositeOne) {
    for (const FilterKind kind : {FilterKind::extended, FilterKind::unscented}) {
        for (std::uint64_t seed = 1; seed <= 40; ++seed) {
            Scenario s = builtin("far-start");
            s.duration_s = 40;
            RunOptions options;
            options.filter = kind;
            options.seed = seed;
            options.statistics_from = 20;
            const Statistics result = run(s, options);
            EXPECT_LT(to_degrees(*result.square_heading.root()), 15) << name_of(kind) << ' ' << seed;
            EXPECT_LT(*result.nees.value(), 25) << name_of(kind) << ' ' << seed;
        }
    }
}

/// The start of the hard course: faults, an unknown offset, a vehicle that stands still at first.
/// Five minutes of pure noise before the vehicle drives off. Whoever looks often enough finds a direction in it.
TEST_P(PoseAccuracy, StandingStillDoesNotLookLikeADirection) {
    Scenario s = builtin("straight");
    s.vehicle.start.speed = 0;
    s.duration_s = 340;
    s.step_s = 0.5;
    s.course = {Order{Order::Kind::stop, 0, 0, 0, 0, 300}, Order{Order::Kind::hold, 0, 0, 0, 5, 100}};
    int false_starts = 0;
    int wrong_directions = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        RunOptions options;
        options.filter = GetParam();
        options.seed = seed;
        options.statistics_from = 330;
        const Statistics result = run(s, options);
        ASSERT_TRUE(result.first_estimate_time.has_value()) << seed;
        if (*result.first_estimate_time < 300) ++false_starts;
        if (*result.square_heading.root() > to_radians(20)) ++wrong_directions;
    }
    EXPECT_LE(false_starts, 1);
    EXPECT_EQ(wrong_directions, 0);
}

TEST(HardStart, NoSeedLocksOut) {
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        for (const char* name : {"hard", "hard-anonymous"}) {
            Scenario s = builtin(name);
            s.duration_s = 60;
            RunOptions options;
            options.seed = seed;
            options.statistics_from = 30;
            const Statistics result = run(s, options);
            EXPECT_LT(result.largest_position_error, 3.0) << name << ' ' << seed;
            EXPECT_EQ(result.steps_with_estimate, 301u) << name << ' ' << seed;
        }
    }
}

class EveryFilter : public testing::TestWithParam<FilterKind> {};
INSTANTIATE_TEST_SUITE_P(All, EveryFilter, testing::ValuesIn(all_filters), name_of_parameter);

/// Somebody carries the vehicle 200 m away. A filter that is sure of itself refuses all fixes from then on, unless it
/// notices that they agree with each other.
TEST_P(EveryFilter, ComesBackAfterTheVehicleWasMoved) {
    std::vector<const char*> names = {"straight", "turns", "stop-and-go"};
    if (GetParam() != FilterKind::linear) names.insert(names.end(), {"turns-beacons", "hard", "hard-anonymous"});
    for (const char* name : names) {
        Scenario s = builtin(name);
        s.gps->outages.clear();
        for (std::uint64_t seed = 1; seed <= 10; ++seed) {
            RunOptions options;
            options.filter = GetParam();
            options.seed = seed;
            Simulation simulation(s, options);
            double back = -1.0;
            Mean late_errors;
            while (!simulation.finished() && simulation.now().time < 100) {
                if (simulation.steps_done() == 500) simulation.displace(140, -143);
                simulation.step();
                const StepRecord& now = simulation.now();
                if (now.time <= 50.0 || !now.estimate) continue;
                const double error = std::hypot(now.estimate->x - now.truth.x, now.estimate->y - now.truth.y);
                if (error < 5.0 && back < 0.0) back = now.time - 50.0;
                if (now.time > 80.0) late_errors.add(error * error);
            }
            EXPECT_TRUE(back > 0.0 && back <= 30.0) << name << ", seed " << seed << ": " << back;
            EXPECT_LT(late_errors.root().value_or(1e9), GetParam() == FilterKind::linear ? 9.0 : 6.0) << name << seed;
        }
    }
}

/// Everything that comes out has to be sane after every event, and the covariance positive definite.
TEST_P(EveryFilter, StaysSaneInEveryScenario) {
    for (const BuiltinScenario& b : builtin_scenarios()) {
        const Scenario s = parse_scenario(b.text, b.name);
        RunOptions options;
        options.filter = GetParam();
        options.seed = 3;
        const Statistics result = run(s, options, [&](const Simulation& simulation) {
            const StepRecord& now = simulation.now();
            ASSERT_GT(now.truth.heading, -pi);
            ASSERT_LE(now.truth.heading, pi);
            if (!now.estimate) return;
            const Estimate& e = *now.estimate;
            for (const double value : {e.x, e.y, e.speed, e.sd_x, e.sd_y, e.sd_speed, *now.nees}) {
                ASSERT_TRUE(std::isfinite(value));
            }
            ASSERT_EQ(e.position_covariance(0, 1), e.position_covariance(1, 0));
            if (e.heading) {
                ASSERT_GT(*e.heading, -pi);
                ASSERT_LE(*e.heading, pi);
                ASSERT_TRUE(std::isfinite(*e.sd_heading));
            }
        });
        EXPECT_GT(result.worst_conditioning, 1e-6) << b.name;
        EXPECT_GT(result.steps_with_estimate, result.steps * 9 / 10) << b.name;
        EXPECT_LE(result.restarts, GetParam() == FilterKind::linear ? 5 : 0) << b.name;
    }
}

/// Circles lead through 180 degrees again and again.
TEST_P(PoseAccuracy, DrivesThroughTheWrapOfTheHeading) {
    Scenario s = builtin("turns-beacons");
    s.course.clear();
    for (int lap = 0; lap < 6; ++lap) {
        for (const double heading : {170.0, -170.0, 90.0, -170.0, 170.0, -90.0, 0.0}) {
            Order order;
            order.kind = Order::Kind::turn;
            order.heading_deg = heading;
            order.speed = 5;
            s.course.push_back(order);
        }
    }
    RunOptions options;
    options.filter = GetParam();
    int crossings = 0;
    double before = 0.0;
    double worst = 0.0;
    run(s, options, [&](const Simulation& simulation) {
        const StepRecord& now = simulation.now();
        if (std::abs(now.truth.heading - before) > pi) ++crossings;
        before = now.truth.heading;
        if (now.estimate && now.time > 5) {
            worst = std::max(worst, std::abs(wrap_angle(*now.estimate->heading - now.truth.heading)));
        }
    });
    EXPECT_GE(crossings, 10);
    EXPECT_LT(to_degrees(worst), 2.0);
}

/// In steady driving the NEES is lower than expected, because the process noise is a reserve for turns and changes of
/// speed. Without this reserve it has to be right, whatever the step and the rate of the gyro. A noise that is scaled
/// wrongly with time would show here.
TEST_P(PoseAccuracy, NeesIsRightWhenTheProcessNoiseFitsTheDrive) {
#ifdef KFS_SANITIZED
    const int runs = 15;
#else
    const int runs = 60;
#endif
    const auto last_nees = [&](const Scenario& s) {
        Mean nees;
        for (int seed = 1; seed <= runs; ++seed) {
            RunOptions options;
            options.filter = GetParam();
            options.seed = static_cast<std::uint64_t>(seed);
            Simulation simulation(s, options);
            while (!simulation.finished()) simulation.step();
            nees.add(simulation.now().nees.value());
        }
        return nees.value().value();
    };
    Scenario s = builtin("straight-beacons");
    s.duration_s = 20;
    s.gyro->offset_deg_s = 0;
    s.filter.offset_sd_deg_s = 0.01;
    s.filter.start_sd = FilterSettings::StartDeviation{3, 5, 1};
    EXPECT_LT(last_nees(s), 4.0);
    s.filter.speed_noise = s.filter.turn_noise_deg = 1e-5;
    // The mean of n runs has a standard deviation of sqrt(10 / n).
    const double tolerance = 3.0 * std::sqrt(10.0 / runs);
    EXPECT_NEAR(last_nees(s), 5.0, tolerance);
    s.step_s = 0.04;
    EXPECT_NEAR(last_nees(s), 5.0, tolerance);
    s.gyro->rate_hz = 3;
    EXPECT_NEAR(last_nees(s), 5.0, tolerance);
}

/// A tunnel: 40 s without GPS and without a gyro. What the filter claims has to cover its errors.
TEST_P(PoseAccuracy, ALongGapWithoutAGyroIsAdmitted) {
    Scenario s = builtin("straight");
    s.gyro.reset();
    s.gps->outages.push_back({295, 206, 120});
    Mean nees_in_gap, square_after;
    int restarts = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        RunOptions options;
        options.filter = GetParam();
        options.seed = seed;
        const Statistics result = run(s, options, [&](const Simulation& simulation) {
            const StepRecord& now = simulation.now();
            if (now.time > 45 && now.time < 79) nees_in_gap.add(now.nees.value());
            if (now.time > 100) square_after.add(std::pow(now.estimate->x - now.truth.x, 2));
        });
        restarts += result.restarts;
    }
    EXPECT_LT(*nees_in_gap.value(), 2 * 4.0);
    EXPECT_LT(*square_after.root(), 4.5);
    EXPECT_LE(restarts, 3) << "the fixes after the gap have to look possible";
}

/// Wrong assumptions about the sensors make the claims of the filter wrong, which the NEES shows.
TEST(Mismatch, ShowsInTheNees) {
    Scenario s = builtin("turns-beacons");
    const double fair = average(s, FilterKind::extended, seeds).nees;
    s.filter.range_noise_m = 0.1 * s.beacons->range_noise_m;
    s.filter.bearing_noise_deg = 0.1 * s.beacons->bearing_noise_deg;
    EXPECT_GT(average(s, FilterKind::extended, seeds, false).nees, 3 * fair);
}

}  // namespace
