#include <gtest/gtest.h>

#include <cmath>

#include "kfs/angle.hpp"
#include "kfs/filter.hpp"
#include "kfs/random.hpp"
#include "linear_filter.hpp"

using namespace kfs;

namespace {

struct Expected {
    double x, y, speed, heading, xx, xy, yy, nees;
};

/// The same fixes as in tests/reference/reference_values.py, where the expected values come from.
void compare_with_reference(double steady_noise, double noise, const Expected& expected) {
    FilterConfig config;
    config.gps_noise = 2.0;
    config.velocity_noise = noise;
    config.steady_velocity_noise = steady_noise;
    LinearFilter filter(config);
    const double fixes[][3] = {{0, 10, -5}, {1, 14, -4}, {2, 19, -1},   {2.5, 21, -1},
                               {4, 26, 4},  {5, 27, 9},  {7.25, 24, 21}, {8, 20, 26}};
    for (const auto& [time, x, y] : fixes) {
        const Judgement judgement = filter.gps(time, {x, y});
        EXPECT_EQ(judgement.verdict, time < 2 ? Verdict::starting : Verdict::used) << time;
        filter.advance(time + 0.2);  // looking in between must not change anything
    }
    filter.advance(9.5);
    const Estimate e = filter.estimate().value();
    EXPECT_NEAR(e.x, expected.x, 1e-9);
    EXPECT_NEAR(e.y, expected.y, 1e-9);
    EXPECT_NEAR(e.speed, expected.speed, 1e-9);
    EXPECT_NEAR(e.heading.value(), expected.heading, 1e-9);
    EXPECT_NEAR(e.position_covariance(0, 0), expected.xx, 1e-9);
    EXPECT_NEAR(e.position_covariance(0, 1), expected.xy, 1e-9);
    EXPECT_NEAR(e.position_covariance(1, 1), expected.yy, 1e-9);
    EXPECT_NEAR(e.sd_x, std::sqrt(expected.xx), 1e-9);
    Truth truth;
    truth.x = 15;
    truth.y = 40;
    truth.heading = 2;
    truth.speed = 3;
    EXPECT_NEAR(filter.nees(truth), expected.nees, 1e-8);
}

TEST(LinearFilter, OneNoiseLevelMatchesNumpy) {
    compare_with_reference(1.5, 1.5, {17.611627571755402, 34.32916408940861, 6.421823878767591, 1.9822017200914115,
                                      16.240139586335815, 0.0, 16.240139586335815, 25.238270321467486});
}

TEST(LinearFilter, TwoNoiseLevelsMatchNumpy) {
    compare_with_reference(0.2, 2.0, {16.62543444616866, 34.68823846390071, 6.770338449450533, 2.036722169157702,
                                      21.430780901169534, -0.2385750540805071, 20.979205884755125, 20.277926013377567});
}

TEST(LinearFilter, HasNoHeadingNearStandstill) {
    FilterConfig config;
    config.start = FilterConfig::Start{};
    config.start->speed = 0.9 * LinearFilter::slowest_with_heading;
    config.start->heading = 1.0;
    EXPECT_FALSE(LinearFilter(config).estimate()->heading);
    config.start->speed = 1.1 * LinearFilter::slowest_with_heading;
    const Estimate moving = *LinearFilter(config).estimate();
    EXPECT_NEAR(moving.heading.value(), 1.0, 1e-12);
    EXPECT_FALSE(moving.gyro_offset);
}

TEST(LinearFilter, IgnoresGyroAndBeacons) {
    LinearFilter filter{FilterConfig{}};
    filter.gps(0, {0, 0});
    filter.gps(1, {5, 0});
    const Estimate before = *filter.estimate();
    EXPECT_EQ(filter.gyro(1, 3.0).verdict, Verdict::ignored);
    for (const Judgement& j : filter.scan(1, {Detection{3, 0, 1}, Detection{4, 1, 2}})) {
        EXPECT_EQ(j.verdict, Verdict::ignored);
    }
    EXPECT_EQ(filter.estimate()->x, before.x);
    EXPECT_EQ(filter.estimate()->sd_x, before.sd_x);
}

/// A truth drawn from exactly the model that the filter assumes: random start, random acceleration, random fixes.
TEST(LinearFilter, IsConsistentWithItsOwnModel) {
    const int runs = 50;
    const int steps = 300;
    std::vector<double> nees(steps, 0.0);
    double nis = 0.0;
    int fixes = 0;
    for (int run = 1; run <= runs; ++run) {
        Random random(static_cast<std::uint64_t>(run), Stream::start_error);
        FilterConfig config;
        config.velocity_noise = config.steady_velocity_noise = 1.0;
        config.gate = false;
        config.max_speed = 1e6;
        config.start = FilterConfig::Start{};
        config.start->position_sd = 5;
        config.start->speed_sd = 2;
        config.start->speed = 8;
        config.start->heading_sd = 0.25;  // 2 m/s across, because across = speed * sd
        const auto filter = make_filter(FilterKind::linear, config);
        double x = 5 * random.normal(), y = 5 * random.normal();
        double vx = 8 + 2 * random.normal(), vy = 2 * random.normal();
        const int parts = 20;
        const double h = 0.1 / parts;
        for (int k = 0; k < steps; ++k) {
            for (int i = 0; i < parts; ++i) {
                x += h * vx;
                y += h * vy;
                vx += std::sqrt(h) * random.normal();
                vy += std::sqrt(h) * random.normal();
            }
            const double time = 0.1 * (k + 1);
            filter->advance(time);
            if (k % 10 == 9) {
                nis += *filter->gps(time, {x + 3 * random.normal(), y + 3 * random.normal()}).nis;
                ++fixes;
            }
            nees[static_cast<std::size_t>(k)] += filter->nees({x, y, std::atan2(vy, vx), std::hypot(vx, vy), 0}) / runs;
        }
    }
    double sum = 0.0;
    int inside = 0;
    for (const double value : nees) {
        sum += value;
        inside += value > 3.26 && value < 4.82 ? 1 : 0;  // 95 % band for 50 runs and 4 components
    }
    EXPECT_NEAR(sum / steps, 4.0, 0.15 * 4);
    EXPECT_GE(inside, steps * 8 / 10);
    EXPECT_NEAR(nis / fixes, 2.0, 0.15 * 2);
}

}  // namespace
