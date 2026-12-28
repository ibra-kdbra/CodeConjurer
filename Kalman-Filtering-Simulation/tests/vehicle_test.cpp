#include "kfs/vehicle.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "driver.hpp"
#include "kfs/angle.hpp"
#include "kfs/scenario.hpp"

using namespace kfs;

namespace {

TEST(Angle, WrapsIntoTheHalfOpenRange) {
    EXPECT_EQ(wrap_angle(pi), pi);
    EXPECT_EQ(wrap_angle(-pi), pi);
    EXPECT_EQ(wrap_angle(0.0), 0.0);
    EXPECT_NEAR(wrap_angle(1077.0 * pi / 180.0), to_radians(-3.0), 1e-12);
    for (double angle = -50.0; angle < 50.0; angle += 0.01) {
        const double wrapped = wrap_angle(angle);
        ASSERT_GT(wrapped, -pi);
        ASSERT_LE(wrapped, pi);
        ASSERT_NEAR(std::sin(wrapped), std::sin(angle), 1e-12);
        ASSERT_NEAR(std::cos(wrapped), std::cos(angle), 1e-12);
    }
}

TEST(Vehicle, ACircleCloses) {
    const double wheelbase = 2.7;
    const double radius = 20.0;
    for (const double speed : {5.0, -5.0}) {
        VehicleState state;
        state.x = 3;
        state.y = -4;
        state.heading = 1.0;
        state.speed = speed;
        state.steering = std::atan(wheelbase / radius);
        const int steps = 1257;  // 0.02 s each would be a little too long; take the exact time instead
        const double seconds = 2 * pi * radius / std::abs(speed) / steps;
        double farthest = 0.0;
        for (int i = 0; i < steps; ++i) {
            state = moved(state, wheelbase, 0.0, seconds);
            farthest = std::max(farthest, std::hypot(state.x - 3, state.y + 4));
        }
        EXPECT_LT(std::hypot(state.x - 3, state.y + 4), 1e-9);
        EXPECT_NEAR(farthest, 2 * radius, 1e-3);
        EXPECT_NEAR(state.turned, speed > 0 ? 2 * pi : -2 * pi, 1e-9);
        EXPECT_NEAR(state.heading, 1.0, 1e-9);
    }
}

/// The equations of the bicycle model, integrated numerically with tiny steps.
VehicleState integrated(VehicleState s, double wheelbase, double acceleration, double seconds) {
    const int steps = 20'000;
    const double h = seconds / steps;
    for (int i = 0; i < steps; ++i) {
        const double v = s.speed + 0.5 * acceleration * h;  // midpoint rule
        const double rate = v * std::tan(s.steering) / wheelbase;
        s.x += h * v * std::cos(s.heading + 0.5 * h * rate);
        s.y += h * v * std::sin(s.heading + 0.5 * h * rate);
        s.heading += h * rate;
        s.speed += acceleration * h;
    }
    return s;
}

TEST(Vehicle, MatchesTheEquationsWhenItAccelerates) {
    for (const double steering : {-0.6, 0.0, 1e-9, 0.3}) {
        for (const double acceleration : {-3.0, 0.0, 2.0}) {
            VehicleState start;
            start.heading = 2.0;
            start.speed = 4.0;  // comes to a stop and goes back at -3 m/s^2
            start.steering = steering;
            const VehicleState expected = integrated(start, 2.5, acceleration, 2.0);
            const VehicleState actual = moved(start, 2.5, acceleration, 2.0);
            EXPECT_NEAR(actual.x, expected.x, 1e-6);
            EXPECT_NEAR(actual.y, expected.y, 1e-6);
            EXPECT_NEAR(wrap_angle(actual.heading - expected.heading), 0.0, 1e-7);
            EXPECT_NEAR(actual.speed, expected.speed, 1e-9);
        }
    }
}

// --- Driver ----------------------------------------------------------------------------------------------------------

/// Drives a course and checks the limits of the vehicle on the way.
struct Drive {
    explicit Drive(const std::string& course, double seconds, const std::string& vehicle = "start = 0 0 0 0") {
        const Scenario scenario = parse_scenario(
            "[scenario]\nduration_s = 1000\n[vehicle]\n" + vehicle + "\n[course]\n" + course, "test");
        Driver driver(scenario);
        state.speed = scenario.vehicle.start.speed;
        state.heading = to_radians(scenario.vehicle.start.heading_deg);
        const double h = 0.02;
        for (int i = 0; i * h < seconds; ++i) {
            const VehicleState before = state;
            const double acceleration = driver.steer(state, h);
            if (driver.given_up()) given_up = *driver.given_up();
            EXPECT_LE(std::abs(acceleration), scenario.vehicle.max_accel + 1e-12);
            EXPECT_LE(std::abs(state.steering), to_radians(scenario.vehicle.max_steer_deg) + 1e-12);
            EXPECT_LE(std::abs(state.steering - before.steering), to_radians(scenario.vehicle.steer_rate_deg_s) * h + 1e-12);
            state = moved(state, scenario.vehicle.wheelbase_m, acceleration, h);
            EXPECT_LE(std::abs(state.speed), scenario.vehicle.max_speed + 1e-9);
            track.push_back(state);
        }
    }
    double closest_to(double x, double y) const {
        double closest = 1e9;
        for (const VehicleState& s : track) closest = std::min(closest, std::hypot(s.x - x, s.y - y));
        return closest;
    }
    VehicleState state;
    std::vector<VehicleState> track;
    int given_up = -1;
};

TEST(Driver, ReachesPointsForwardAndInReverse) {
    const Drive drive("goto 30 10 6\ngoto 10 40 6\ngoto 30 60 -3\n", 60);
    EXPECT_LT(drive.closest_to(30, 10), Driver::arrival_radius);
    EXPECT_LT(drive.closest_to(10, 40), Driver::arrival_radius);
    EXPECT_LT(drive.closest_to(30, 60), Driver::arrival_radius);
    EXPECT_NEAR(std::min_element(drive.track.begin(), drive.track.end(), [](auto& a, auto& b) {
                    return a.speed < b.speed;
                })->speed, -3.0, 1e-9);
    EXPECT_EQ(drive.state.speed, 0.0) << "brakes after the last order";
    EXPECT_EQ(drive.given_up, -1);
}

TEST(Driver, HoldKeepsASpeedForATime) {
    const Drive drive("hold 10 6\n", 30, "start = 0 0 0 6");
    EXPECT_NEAR(drive.track[499].x, 60, 1e-6);
    // Braking with 2.5 m/s^2 from 6 m/s takes 7.2 m; one step of 0.02 s more or less does not matter.
    EXPECT_NEAR(drive.state.x, 60 + 6 * 6 / (2 * 2.5), 0.15);
    EXPECT_EQ(drive.state.y, 0);
}

TEST(Driver, TurnEndsAtTheHeading) {
    for (const double target : {180.0, -90.0, 30.0}) {
        for (const double speed : {5.0, -3.0}) {
            const Drive drive("turn " + std::to_string(target) + ' ' + std::to_string(speed) + "\nhold 2 " +
                                  std::to_string(speed) + "\n", 40);
            EXPECT_LT(std::abs(wrap_angle(drive.state.heading - to_radians(target))), to_radians(3)) << speed;
            EXPECT_EQ(drive.given_up, -1);
        }
    }
}

TEST(Driver, StopWaitsAtStandstill) {
    const Drive drive("stop 3\nhold 100 2\n", 10, "start = 0 0 0 5");
    int standing = 0;
    for (const VehicleState& s : drive.track) standing += s.speed == 0.0 ? 1 : 0;
    EXPECT_NEAR(standing * 0.02, 3.0, 0.05);
    EXPECT_EQ(drive.state.speed, 2.0);
}

TEST(Driver, GivesUpAPointInsideTheTurningCircle) {
    // 3 m beside the vehicle, but the smallest circle has a radius of 2.7 / tan(20 deg) = 7.4 m.
    const Drive drive("goto 0 3 8\ngoto 200 0 8\n", 80, "start = 0 0 0 8\nmax_steer_deg = 20");
    EXPECT_EQ(drive.given_up, 0);
    EXPECT_LT(drive.closest_to(200, 0), Driver::arrival_radius) << "goes on with the next order";
    EXPECT_LE(std::abs(drive.state.turned), Driver::give_up_turn + 2 * pi);
}

TEST(Driver, WithoutACourseItBrakes) {
    const Drive drive("", 10, "start = 0 0 0 -4");
    EXPECT_EQ(drive.state.speed, 0.0);
    EXPECT_NEAR(drive.state.x, -4 * 4 / (2 * 2.5), 1e-9);
}

}  // namespace
