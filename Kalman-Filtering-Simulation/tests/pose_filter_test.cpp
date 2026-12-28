// The extended and the unscented filter, tested without the vehicle simulation.

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "kfs/angle.hpp"
#include "kfs/filter.hpp"
#include "kfs/random.hpp"
#include "kfs/statistics.hpp"
#include "pose_filter.hpp"
#include "support.hpp"

using namespace kfs;

namespace {

constexpr double nan = std::numeric_limits<double>::quiet_NaN();
constexpr double infinity = std::numeric_limits<double>::infinity();

class PoseFilters : public testing::TestWithParam<FilterKind> {
protected:
    std::unique_ptr<Filter> make(const FilterConfig& config) const { return make_filter(GetParam(), config); }
};

INSTANTIATE_TEST_SUITE_P(Both, PoseFilters, testing::Values(FilterKind::extended, FilterKind::unscented),
                         test::name_of_parameter);

FilterConfig known_start(double heading = 0.0, double speed = 5.0) {
    FilterConfig config;
    config.gyro_rate = 10.0;
    config.start = FilterConfig::Start{};
    config.start->heading = heading;
    config.start->speed = speed;
    return config;
}

/// A truth drawn from exactly the model that the filter assumes. The gyro samples contain the turn rate that somebody
/// at the wheel has chosen; what happens on top of that is process noise.
struct MatchedRun {
    MatchedRun(FilterKind kind, std::uint64_t seed, bool with_gyro, bool with_beacons)
        : random(seed, Stream::start_error) {
        config.gps_noise = 3;
        config.gyro_noise = 0.002;
        config.offset_walk = 0.001;
        config.offset_sd = 0.05;
        config.speed_noise = 0.5;
        config.turn_noise = 0.01;
        config.free_turn_noise = 0.05;
        config.range_noise = 1;
        config.bearing_noise = 0.02;
        config.gate = false;
        if (with_gyro) config.gyro_rate = 10.0;
        if (with_beacons) {
            for (int i = 0; i < 200; ++i) config.beacons.emplace_back(random.between(-50, 350), random.between(-200, 200));
        }
        FilterConfig::Start start;
        start.speed = 6;
        start.position_sd = 2;
        start.heading_sd = 0.05;
        start.speed_sd = 0.5;
        config.start = start;
        filter = make_filter(kind, config);
        x = 2 * random.normal();
        y = 2 * random.normal();
        heading = 0.05 * random.normal();
        speed = 6 + 0.5 * random.normal();
        offset = with_gyro ? 0.05 * random.normal() : 0.0;
    }

    /// 0.1 s; returns the NEES.
    double step() {
        const double wanted = config.gyro_rate ? 0.3 * std::sin(0.02 * k) : 0.0;
        const double turn = config.gyro_rate ? config.turn_noise : config.free_turn_noise;
        const int parts = 20;
        const double h = 0.1 / parts;
        for (int i = 0; i < parts; ++i) {
            x += h * speed * std::cos(heading + 0.5 * h * wanted);
            y += h * speed * std::sin(heading + 0.5 * h * wanted);
            heading += h * wanted + turn * std::sqrt(h) * random.normal();
            speed += config.speed_noise * std::sqrt(h) * random.normal();
        }
        const double time = 0.1 * ++k;
        if (config.gyro_rate) {
            // The assumed offset is that of the interval; its walk is slow enough not to matter within one.
            filter->gyro(time, wanted + offset + config.gyro_noise * random.normal());
            offset += config.offset_walk * std::sqrt(0.1) * random.normal();
        } else {
            filter->advance(time);
        }
        if (k % 10 == 0) {
            gps_nis.add(*filter->gps(time, {x + 3 * random.normal(), y + 3 * random.normal()}).nis);
        }
        std::vector<Detection> detections;
        for (std::size_t b = 0; b < config.beacons.size(); ++b) {
            const double dx = config.beacons[b].x() - x;
            const double dy = config.beacons[b].y() - y;
            if (k % 2 != 0 || std::hypot(dx, dy) > 60 || std::hypot(dx, dy) < 10) continue;
            detections.push_back({std::hypot(dx, dy) + random.normal(),
                                  wrap_angle(std::atan2(dy, dx) - heading + 0.02 * random.normal()), b + 1});
        }
        for (const Judgement& j : filter->scan(time, detections)) {
            if (j.nis) beacon_nis.add(*j.nis);
        }
        return filter->nees({x, y, wrap_angle(heading), speed, offset});
    }

    Random random;
    FilterConfig config;
    std::unique_ptr<Filter> filter;
    double x, y, heading, speed, offset;
    int k = 0;
    Mean gps_nis, beacon_nis;
};

TEST_P(PoseFilters, AreConsistentWithTheirOwnModel) {
    struct Case {
        bool gyro, beacons;
        double low, high;  // 95 % band of the mean over 50 runs
    };
    for (const Case& c : {Case{true, true, 4.16, 5.91}, Case{true, false, 4.16, 5.91}, Case{false, true, 3.26, 4.82}}) {
        const int runs = 50;
        const int steps = 300;
        std::vector<double> nees(steps, 0.0);
        Mean gps_nis, beacon_nis;
        int components = 0;
        for (int seed = 1; seed <= runs; ++seed) {
            MatchedRun run(GetParam(), static_cast<std::uint64_t>(seed), c.gyro, c.beacons);
            components = run.filter->components();
            for (double& sum : nees) sum += run.step() / runs;
            gps_nis.add(*run.gps_nis.value());
            if (c.beacons) beacon_nis.add(*run.beacon_nis.value());
        }
        Mean all;
        int inside = 0;
        for (const double value : nees) {
            all.add(value);
            inside += value > c.low && value < c.high ? 1 : 0;
        }
        EXPECT_NEAR(*all.value(), components, 0.15 * components) << c.gyro << c.beacons;
        EXPECT_GE(inside, steps * 8 / 10) << c.gyro << c.beacons;
        EXPECT_NEAR(*gps_nis.value(), 2, 0.3) << c.gyro << c.beacons;
        if (c.beacons) {
            EXPECT_NEAR(*beacon_nis.value(), 2, 0.3) << c.gyro << c.beacons;
        }
    }
}

TEST_P(PoseFilters, PredictOverTheTimeThatHasPassed) {
    for (const double interval : {0.05, 0.2, 1.0}) {
        FilterConfig config = known_start(0.0, 5.0);
        config.gyro_rate = 1.0 / interval;
        // The mean of all places that an uncertain direction leads to lies nearer than the end of the straight line.
        config.start->heading_sd = config.offset_sd = config.turn_noise = 1e-4;
        const auto filter = make(config);
        for (double time = interval; time < 10.0001; time += interval) filter->gyro(time, 0.0);
        EXPECT_NEAR(filter->estimate()->x, 50.0, 0.1) << interval;
        EXPECT_NEAR(filter->estimate()->speed, 5.0, 1e-9);
    }
}

TEST_P(PoseFilters, MoveOnWithoutAnyMeasurement) {
    FilterConfig config = known_start(pi / 2, 5.0);
    config.gyro_rate.reset();
    config.start->heading_sd = 1e-6;
    config.free_turn_noise = 1e-6;
    const auto filter = make(config);
    double last_sd = 0.0;
    for (int second = 1; second <= 10; ++second) {
        filter->advance(second);
        EXPECT_NEAR(filter->estimate()->y, 5.0 * second, 1e-6);
        EXPECT_GT(filter->estimate()->sd_y, last_sd);
        last_sd = filter->estimate()->sd_y;
    }
    EXPECT_FALSE(filter->estimate()->gyro_offset) << "there is no gyro";
}

TEST_P(PoseFilters, HeadingAfterAGyroSampleDoesNotDependOnOtherSensors) {
    // A fix between two gyro samples splits the interval. The sample is the mean over all of it.
    FilterConfig config = known_start();
    config.offset_sd = 1e-9;
    config.gps_noise = 1e6;  // so that the fix itself says nothing
    const auto plain = make(config);
    const auto split = make(config);
    double rate = 0.0;
    for (int k = 1; k <= 50; ++k) {
        rate += 0.02;
        split->gps(0.1 * k - 0.06, {0, 0});
        plain->gyro(0.1 * k, rate);
        split->gyro(0.1 * k, rate);
    }
    EXPECT_NEAR(wrap_angle(*plain->estimate()->heading - *split->estimate()->heading), 0.0, 1e-9);
}

TEST_P(PoseFilters, AFixMayArriveBeforeTheGyroSampleOfTheSameMoment) {
    FilterConfig config = known_start();
    config.offset_sd = 1e-9;
    config.gps_noise = 1e6;
    const auto gyro_first = make(config);
    const auto fix_first = make(config);
    double heading = 0.0;
    for (int k = 1; k <= 25; ++k) {
        const double rate = 0.02 * k;
        heading += 0.1 * rate;
        gyro_first->gyro(0.1 * k, rate);
        gyro_first->gps(0.1 * k, {0, 0});
        fix_first->gps(0.1 * k, {0, 0});
        fix_first->gyro(0.1 * k, rate);
    }
    EXPECT_NEAR(*gyro_first->estimate()->heading, heading, 1e-6);
    EXPECT_NEAR(*fix_first->estimate()->heading, heading, 1e-6);
}

TEST_P(PoseFilters, MatchNumpy) {
    // The same events as in tests/reference/reference_values.py, where the expected values come from.
    FilterConfig config;
    config.gps_noise = 3;
    config.range_noise = 1;
    config.bearing_noise = 0.02;
    config.gyro_noise = 0.01;
    config.gyro_rate = 4;
    config.offset_walk = 0.002;
    config.offset_sd = 0.05;
    config.turn_noise = 0.03;
    config.speed_noise = 0.5;
    config.beacons = {{-10, 15}};
    config.start = FilterConfig::Start{{1, -1}, 0.2, 4.5, 2.0, 0.3, 1.0};
    const auto filter = make(config);
    for (int k = 1; k <= 28; ++k) {
        const double t = 0.25 * k;
        const double x = 8 * std::sin(0.5 * t);
        const double y = 8 - 8 * std::cos(0.5 * t);
        filter->gyro(t, 0.52 + 0.01 * (k % 3 - 1));
        if (k % 4 == 0) {
            ASSERT_EQ(filter->gps(t, {x + 2 * std::sin(k), y + 2 * std::cos(3 * k)}).verdict, Verdict::used);
        }
        if (k % 6 == 0) {
            const Detection echo{std::hypot(-10 - x, 15 - y) + std::sin(2 * k),
                                 wrap_angle(std::atan2(15 - y, -10 - x) - 0.5 * t + 0.02 * std::cos(k)), 1};
            ASSERT_EQ(filter->scan(t, {echo})[0].verdict, Verdict::used);
        }
    }
    const bool extended = GetParam() == FilterKind::extended;
    const std::vector<double> expected =
        extended ? std::vector<double>{-3.148818397001452, 15.572953045150157, -2.7747117460735535, 3.974318605771064,
                                       0.015573636277110359, 1.1810655490280186, 0.5355698502621103, 0.10030472788346001,
                                       0.7677365105228772, 0.021043504081650247, -0.17361148203683346}
                 : std::vector<double>{-3.1763716413826444, 15.406102753127836, -2.781928863589069, 3.9318436247364557,
                                       0.01645947882742414, 1.181066488735876, 0.5486450211525814, 0.10486931833804104,
                                       0.7698894250146009, 0.022003913951289363, -0.16877614417811598};
    const Estimate e = *filter->estimate();
    const std::vector<double> actual = {e.x,    e.y,    *e.heading,    e.speed,    *e.gyro_offset,
                                        e.sd_x, e.sd_y, *e.sd_heading, e.sd_speed, *e.sd_gyro_offset,
                                        e.position_covariance(0, 1)};
    for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(actual[i], expected[i], 1e-8) << i;
}

TEST_P(PoseFilters, KnowLessAndLessWithoutMeasurements) {
    // A minute without GPS and without a gyro. In the end every direction is possible, but nothing may suggest that
    // the filter knows more than before.
    FilterConfig config = known_start(0.5, 5.0);
    config.gyro_rate.reset();
    const auto filter = make(config);
    double last_heading_sd = 0.0;
    double last_position_sd = 0.0;
    for (int k = 1; k <= 600; ++k) {
        const double time = 0.1 * k;
        filter->advance(time);
        const Estimate e = *filter->estimate();
        const double position_sd = std::hypot(e.sd_x, e.sd_y);
        ASSERT_GT(*e.sd_heading, last_heading_sd) << time;
        ASSERT_GT(position_sd, last_position_sd) << time;
        last_heading_sd = *e.sd_heading;
        last_position_sd = position_sd;
        // Straight on is the most likely way of all.
        ASSERT_LT(filter->nees({5 * time * std::cos(0.5), 5 * time * std::sin(0.5), 0.5, 5.0, 0.0}), 4.0) << time;
        ASSERT_GT(filter->conditioning(), 0.0);
    }
    EXPECT_GT(last_position_sd, 200.0) << "the vehicle may have turned back, or driven 300 m";
}

TEST_P(PoseFilters, NeesKnowsThatDirectionsRepeat) {
    // The offset is wrong by one standard deviation, which adds up to more than half a circle.
    FilterConfig config = known_start(0.0, 0.0);
    config.start->speed_sd = 1e-3;
    config.speed_noise = 1e-3;
    config.offset_sd = 0.09;
    const auto filter = make(config);
    for (int k = 1; k <= 1000; ++k) {
        const double time = 0.1 * k;
        filter->gyro(time, 0.0);
        ASSERT_LT(filter->nees({0, 0, wrap_angle(-0.09 * time), 0, 0.09}), 1.5) << time;
    }
    EXPECT_GT(filter->nees({0, 0, 0, 0, 0.09}), 100) << "this direction does not go with that offset";
}

TEST_P(PoseFilters, TimeNeverRunsBackwards) {
    FilterConfig config = known_start();
    config.start->heading_sd = config.offset_sd = config.turn_noise = 1e-6;
    const auto filter = make(config);
    filter->gyro(1.0, 0.0);
    const double x = filter->estimate()->x;
    filter->advance(0.5);
    filter->gyro(0.7, 0.0);
    filter->advance(nan);
    filter->advance(infinity);
    EXPECT_EQ(filter->estimate()->x, x);
    filter->advance(1.1);
    EXPECT_NEAR(filter->estimate()->x, x + 0.5, 1e-6);
}

TEST_P(PoseFilters, ASilentGyroIsNotTrustedForEver) {
    const auto filter = make(known_start(0.0, 5.0));
    for (int k = 1; k <= 10; ++k) filter->gyro(0.1 * k, 0.5);
    filter->advance(1.2);
    const double turning = *filter->estimate()->heading;
    EXPECT_NEAR(turning, 0.6, 1e-3) << "the last value holds for a moment";
    filter->advance(3.0);
    EXPECT_NEAR(*filter->estimate()->heading, turning, 0.05) << "then the filter stops turning";
    EXPECT_GT(*filter->estimate()->sd_heading, 0.4) << "and says that it does not know";
}

TEST_P(PoseFilters, RejectWhatIsNotANumber) {
    FilterConfig config = known_start();
    config.beacons = {{20, 0}};
    const auto filter = make(config);
    filter->gps(0.0, {0.5, 0.5});
    const Estimate before = *filter->estimate();
    for (const double bad : {nan, infinity, -infinity, 1e300, -1e10}) {
        EXPECT_EQ(filter->gps(0.0, {bad, 0}).verdict, Verdict::invalid);
        EXPECT_EQ(filter->gps(0.0, {0, bad}).verdict, Verdict::invalid);
        EXPECT_EQ(filter->gyro(0.0, bad).verdict, Verdict::invalid);
        const auto judgements = filter->scan(0.0, {{bad, 0, 1}, {20, bad, 1}, {-1, 0, 1}, {0, 0, 1}});
        for (const Judgement& j : judgements) EXPECT_EQ(j.verdict, Verdict::invalid);
    }
    EXPECT_EQ(filter->estimate()->x, before.x);
    EXPECT_EQ(filter->estimate()->sd_x, before.sd_x);
}

TEST_P(PoseFilters, SkipUnknownAndTooCloseBeacons) {
    FilterConfig config = known_start();
    config.start->position_sd = 0.1;
    config.beacons = {{0.5, 0}, {20, 0}};
    const auto filter = make(config);
    const auto judgements = filter->scan(0.0, {{0.5, 0, 1}, {20.1, 0.01, 2}, {20, 0, 0}, {20, 0, 3}, {20, 0, SIZE_MAX}});
    EXPECT_EQ(judgements[0].verdict, Verdict::too_close);
    EXPECT_EQ(judgements[1].verdict, Verdict::used);
    EXPECT_EQ(judgements[1].beacon, 2u);
    EXPECT_EQ(judgements[2].verdict, Verdict::unknown);
    EXPECT_EQ(judgements[3].verdict, Verdict::unknown);
    EXPECT_EQ(judgements[4].verdict, Verdict::unknown);
}

TEST_P(PoseFilters, TestMeasurementsAgainstTheChiSquareLimit) {
    EXPECT_NEAR(chi_square_limit_2(0.999), 13.8155, 1e-4);
    EXPECT_NEAR(chi_square_limit_2(0.95), 5.9915, 1e-4);
    FilterConfig config = known_start();
    const double sd = std::sqrt(config.gps_noise * config.gps_noise + 1.0);  // innovation of the first fix
    const double limit = sd * std::sqrt(13.8155);
    EXPECT_EQ(make(config)->gps(0, {limit * 0.999, 0}).verdict, Verdict::used);
    const auto filter = make(config);
    const Judgement refused = filter->gps(0, {limit * 1.001, 0});
    EXPECT_EQ(refused.verdict, Verdict::rejected);
    EXPECT_NEAR(refused.nis.value(), 13.8155 * 1.001 * 1.001, 1e-3);
    EXPECT_EQ(filter->estimate()->x, 0.0) << "a refused fix changes nothing";
    config.gate = false;
    EXPECT_EQ(make(config)->gps(0, {limit * 10, 0}).verdict, Verdict::used);
}

TEST_P(PoseFilters, AssignOnlyWhatIsClear) {
    FilterConfig config = known_start();
    config.scan_has_identity = false;
    config.start->position_sd = 0.3;
    config.start->heading_sd = 0.01;
    config.range_noise = 0.5;
    config.bearing_noise = 0.01;
    config.beacons = {{30, 0}, {0, 30}, {0.2, 30.2}, {-30, 0}};
    const auto filter = make(config);
    const auto judgements = filter->scan(0.0, {
                                                  {30.2, 0.005, 0},                    // clearly beacon 1
                                                  {30.1, pi / 2, 0},                   // 2 or 3
                                                  {20.0, 1.0, 0},                      // nothing there
                                                  {29.9, pi - 0.01, 0},                // 4, on the other side of the wrap
                                                  {30.0, 0.001, 0},                    // 1 again: each beacon once per scan
                                              });
    EXPECT_EQ(judgements[1].verdict, Verdict::unassigned);
    EXPECT_EQ(judgements[2].verdict, Verdict::unassigned);
    EXPECT_EQ(judgements[3].verdict, Verdict::used);
    EXPECT_EQ(judgements[3].beacon, 4u);
    const int first = judgements[0].verdict == Verdict::used ? 1 : 0;
    const int again = judgements[4].verdict == Verdict::used ? 1 : 0;
    EXPECT_EQ(first + again, 1);
}

// --- Finding the start -----------------------------------------------------------------------------------------------

struct Feeder {
    Feeder(Filter& f, double heading_, double speed_) : filter(f), heading(heading_), speed(speed_) {}
    /// Feeds exact fixes and gyro samples of a straight drive.
    void drive(int seconds) {
        for (int i = 0; i < seconds * 10; ++i) {
            time = 0.1 * ++k;
            filter.gyro(time, 0.0);
            // Smaller than the noise, but not exactly the same twice.
            if (k % 10 == 0) filter.gps(time, {x() + 0.01 * (k % 3), y()});
        }
    }
    double x() const { return speed * time * std::cos(heading); }
    double y() const { return speed * time * std::sin(heading); }
    Filter& filter;
    double heading, speed;
    double time = 0.0;
    int k = 0;
};

TEST_P(PoseFilters, FindTheirStartInEveryDirection) {
    for (int degrees = -165; degrees <= 180; degrees += 15) {
        for (const bool backwards : {false, true}) {
            FilterConfig config;
            config.gyro_rate = 10;
            config.gps_noise = 1;
            config.starts_backwards = backwards;
            const auto filter = make(config);
            EXPECT_FALSE(filter->estimate());
            const double heading = to_radians(degrees);
            Feeder feeder(*filter, heading, backwards ? -5.0 : 5.0);
            feeder.drive(20);
            ASSERT_TRUE(filter->estimate());
            EXPECT_NEAR(to_degrees(wrap_angle(*filter->estimate()->heading - heading)), 0.0, 1.0) << degrees;
            EXPECT_NEAR(filter->estimate()->speed, backwards ? -5.0 : 5.0, 0.1);
            EXPECT_EQ(filter->restarts(), 0);
        }
    }
}

TEST_P(PoseFilters, DoNotStartFromOneFixOrFromRepetitions) {
    FilterConfig config;
    config.gyro_rate = 10;
    const auto filter = make(config);
    EXPECT_EQ(filter->gps(0, {500, 500}).verdict, Verdict::starting);
    EXPECT_FALSE(filter->estimate());
    for (int k = 1; k < 30; ++k) filter->gps(k, {500, 500});
    EXPECT_FALSE(filter->estimate()) << "a stuck receiver confirms nothing";
}

TEST_P(PoseFilters, AFaultyFirstFixDoesNoHarm) {
    FilterConfig config;
    config.gyro_rate = 10;
    const auto filter = make(config);
    filter->gps(0, {900, -900});
    Feeder feeder(*filter, 0.3, 6.0);
    feeder.drive(15);
    ASSERT_TRUE(filter->estimate());
    EXPECT_NEAR(filter->estimate()->x, feeder.x(), 1.0);
    EXPECT_NEAR(filter->estimate()->y, feeder.y(), 1.0);
    EXPECT_EQ(filter->restarts(), 0);
}

TEST_P(PoseFilters, StartFromOneScanOfKnownBeacons) {
    FilterConfig config;
    config.gyro_rate = 10;
    config.beacons = {{30, 0}, {0, 40}, {-25, -10}, {10, -35}};
    const double x = 3, y = -2, heading = to_radians(130);
    std::vector<Detection> scan;
    for (std::size_t b = 0; b < config.beacons.size(); ++b) {
        const double dx = config.beacons[b].x() - x, dy = config.beacons[b].y() - y;
        scan.push_back({std::hypot(dx, dy), wrap_angle(std::atan2(dy, dx) - heading), b + 1});
    }
    const auto filter = make(config);
    const std::vector<Detection> two(scan.begin(), scan.begin() + 2);
    for (const Judgement& j : filter->scan(0.0, two)) EXPECT_EQ(j.verdict, Verdict::starting);
    EXPECT_FALSE(filter->estimate()) << "two beacons and no fix: nothing confirms them";
    scan[3].range = 5;  // one detection is wrong
    filter->scan(0.2, scan);
    ASSERT_TRUE(filter->estimate());
    EXPECT_NEAR(filter->estimate()->x, x, 0.5);
    EXPECT_NEAR(filter->estimate()->y, y, 0.5);
    EXPECT_NEAR(wrap_angle(*filter->estimate()->heading - heading), 0.0, 0.03);
}

TEST_P(PoseFilters, AHopelesslyDoubtfulPositionIsFoundAnewFromTheBeacons) {
    // 60 m of doubt: any of these beacons may be right beside the vehicle, so none of them can improve the estimate.
    FilterConfig config = known_start(0.0, 0.0);
    config.beacons = {{30, 0}, {0, 40}, {-25, -10}, {10, -35}};
    config.start->position = {50, -20};
    config.start->position_sd = 60;
    const double x = 3, y = -2, heading = to_radians(130);
    std::vector<Detection> scan;
    for (std::size_t b = 0; b < config.beacons.size(); ++b) {
        const double dx = config.beacons[b].x() - x, dy = config.beacons[b].y() - y;
        scan.push_back({std::hypot(dx, dy), wrap_angle(std::atan2(dy, dx) - heading), b + 1});
    }
    const auto filter = make(config);
    for (const Judgement& j : filter->scan(0.0, {scan[0], scan[1]})) EXPECT_EQ(j.verdict, Verdict::too_close);
    EXPECT_EQ(filter->restarts(), 0) << "two beacons are not enough";
    EXPECT_EQ(filter->estimate()->x, 50);
    filter->scan(0.2, scan);
    EXPECT_EQ(filter->restarts(), 1);
    EXPECT_NEAR(filter->estimate()->x, x, 0.5);
    EXPECT_NEAR(filter->estimate()->y, y, 0.5);
    EXPECT_NEAR(wrap_angle(*filter->estimate()->heading - heading), 0.0, 0.03);
    for (const Judgement& j : filter->scan(0.4, scan)) EXPECT_EQ(j.verdict, Verdict::used);
    EXPECT_EQ(filter->restarts(), 1);
}

TEST_P(PoseFilters, StartAnewAfterSeveralRefusedFixesThatAgree) {
    const auto filter = make(known_start(0.0, 0.0));
    int k = 0;
    const auto fix = [&](double x, double y) {
        ++k;
        return filter->gps(k, {x + 0.01 * k, y}).verdict;
    };
    // Wild faults never agree with each other, so they do not count.
    for (int i = 0; i < 20; ++i) EXPECT_EQ(fix(i % 2 == 0 ? 5000.0 : -5000.0, 300.0 * i), Verdict::rejected);
    EXPECT_EQ(filter->restarts(), 0);
    EXPECT_EQ(fix(0, 0), Verdict::used) << "and the filter is still where it was";
    for (int i = 0; i < 4; ++i) fix(3000 + 6 * i, 100);
    EXPECT_EQ(filter->restarts(), 0) << "not after four";
    fix(3024, 100);
    EXPECT_EQ(filter->restarts(), 1);
    ASSERT_TRUE(filter->estimate());
    EXPECT_NEAR(filter->estimate()->x, 3024, 5);
}

TEST_P(PoseFilters, ReportABrokenCovariance) {
    FilterConfig config = known_start();
    config.start->position_sd = nan;
    const auto filter = make(config);
    EXPECT_THROW(filter->gps(1.0, {0, 0}), FilterError);
}

/// Random measurements, sane and insane, in random order. Nothing may crash, and what comes out has to be finite.
TEST(AnyFilter, SurvivesGarbage) {
    for (const FilterKind kind : all_filters) {
        for (const bool identity : {true, false}) {
            Random random(11, Stream::gyro);
            FilterConfig config;
            config.gyro_rate = 10;
            config.scan_has_identity = identity;
            for (int i = 0; i < 40; ++i) config.beacons.emplace_back(random.between(-100, 100), random.between(-100, 100));
            const auto filter = make_filter(kind, config);
            const auto number = [&]() {
                switch (random.below(12)) {
                    case 0: return nan;
                    case 1: return infinity;
                    case 2: return -1e300;
                    case 3: return 1e9;
                    case 4: return 0.0;
                    default: return 50.0 * random.normal();
                }
            };
            double time = 0.0;
            for (int i = 0; i < 3000; ++i) {
                time += 0.05 * random.uniform();
                switch (random.below(4)) {
                    case 0: filter->gps(time, {number(), number()}); break;
                    case 1: filter->gyro(time, random.chance(0.1) ? number() : 0.1 * random.normal()); break;
                    case 2: {
                        std::vector<Detection> scan;
                        for (std::uint64_t left = random.below(8); left > 0; --left) {
                            scan.push_back({number(), number(), random.below(50)});
                        }
                        filter->scan(time, scan);
                        break;
                    }
                    default: filter->advance(random.chance(0.05) ? (random.chance(0.5) ? nan : infinity) : time); break;
                }
                const std::optional<Estimate> e = filter->estimate();
                if (!e) continue;
                for (const double value : {e->x, e->y, e->speed, e->sd_x, e->sd_y, e->sd_speed, e->heading.value_or(0)}) {
                    ASSERT_TRUE(std::isfinite(value)) << name_of(kind) << ' ' << i;
                }
                if (e->heading) {
                    ASSERT_GT(*e->heading, -pi);
                    ASSERT_LE(*e->heading, pi);
                }
                ASSERT_GT(filter->conditioning(), 0.0);
            }
        }
    }
}

}  // namespace
