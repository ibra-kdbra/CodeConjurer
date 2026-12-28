#include "sensors.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <map>

#include "kfs/angle.hpp"

using namespace kfs;

namespace {

Scenario scenario(const std::string& sensors) { return parse_scenario(sensors, "test"); }

/// A vehicle that goes along x with 2 m/s and turns with 0.1 rad/s without leaving its line, which no real one can.
VehicleState at(double time) {
    VehicleState state;
    state.x = 2.0 * time;
    state.speed = 2.0;
    state.turned = 0.1 * time;
    state.heading = wrap_angle(state.turned);
    return state;
}

struct Taken {
    double time;
    std::optional<Sample> sample;
};

std::vector<Taken> take(Sensors& sensors, double until, const std::function<VehicleState(double)>& truth = at) {
    std::vector<Taken> samples;
    while (sensors.next_time() <= until) {
        const double time = sensors.next_time();
        samples.push_back({time, sensors.take(truth(time))});
    }
    return samples;
}

TEST(Sensors, SampleTimesDoNotDrift) {
    Sensors sensors(scenario("[gps]\nrate_hz = 0.7\n[gyro]\nrate_hz = 7\n"), 1);
    int fixes = 0;
    int turns = 0;
    for (const Taken& t : take(sensors, 100'000)) {
        if (std::holds_alternative<GpsSample>(*t.sample)) {
            ASSERT_EQ(t.time, fixes++ / 0.7);
        } else {
            ASSERT_EQ(t.time, ++turns / 7.0) << "the first gyro sample is the mean of the first interval";
        }
    }
    EXPECT_EQ(fixes, 70'001);
    EXPECT_EQ(turns, 700'000);
}

TEST(Sensors, SwitchedOffSensorsAreNeverDue) {
    EXPECT_TRUE(std::isinf(Sensors(scenario(""), 1).next_time()));
}

TEST(Gps, NoiseHasTheRightSizeAndNoBias) {
    Sensors sensors(scenario("[gps]\nrate_hz = 1\nnoise_m = 3\n"), 4);
    double sum_x = 0, sum_y = 0, xx = 0, yy = 0, xy = 0;
    const std::vector<Taken> samples = take(sensors, 20'000);
    for (const Taken& t : samples) {
        const GpsSample& fix = std::get<GpsSample>(*t.sample);
        EXPECT_FALSE(fix.faulty);
        const double dx = fix.x - 2.0 * t.time;
        sum_x += dx;
        sum_y += fix.y;
        xx += dx * dx;
        yy += fix.y * fix.y;
        xy += dx * fix.y;
    }
    const double n = static_cast<double>(samples.size());
    EXPECT_NEAR(sum_x / n, 0, 0.07);
    EXPECT_NEAR(sum_y / n, 0, 0.07);
    EXPECT_NEAR(std::sqrt(xx / n), 3, 0.05);
    EXPECT_NEAR(std::sqrt(yy / n), 3, 0.05);
    EXPECT_NEAR(xy / n / 9, 0, 0.03);
}

TEST(Gps, FaultKinds) {
    const std::string head = "[gps]\nnoise_m = 0\nfault_probability = 0.2\nfault_size_m = 50\nfault_kind = ";
    for (const char* kind : {"jump", "origin", "stuck"}) {
        Sensors sensors(scenario(head + kind), 2);
        std::optional<GpsSample> last;
        int faulty = 0;
        const std::vector<Taken> samples = take(sensors, 5000);
        for (const Taken& t : samples) {
            if (!t.sample) continue;
            const GpsSample& fix = std::get<GpsSample>(*t.sample);
            const double error = std::hypot(fix.x - 2.0 * t.time, fix.y);
            if (!fix.faulty) {
                EXPECT_EQ(error, 0);
            } else if (kind == std::string("jump")) {
                EXPECT_NEAR(error, 50, 1e-9);
            } else if (kind == std::string("origin")) {
                EXPECT_EQ(fix.x, 0);
                EXPECT_EQ(fix.y, 0);
            } else {
                EXPECT_EQ(fix.x, last->x);
                EXPECT_EQ(fix.y, last->y);
            }
            faulty += fix.faulty ? 1 : 0;
            last = fix;
        }
        EXPECT_NEAR(faulty / 5000.0, 0.2, 0.02) << kind;
    }
}

TEST(Gps, OutageRegions) {
    const std::string circle = "[gps]\nnoise_m = 0\noutage = 20 0 5\noutage_kind = ";
    Sensors silent(scenario(circle + "silent"), 1);
    Sensors faulty(scenario(circle + "faulty\nfault_kind = origin"), 1);
    const auto quiet = take(silent, 20);
    const auto wrong = take(faulty, 20);
    ASSERT_EQ(quiet.size(), 21u);
    for (std::size_t i = 0; i < quiet.size(); ++i) {
        const bool inside = std::abs(2.0 * quiet[i].time - 20) < 5;
        EXPECT_EQ(quiet[i].sample.has_value(), !inside) << quiet[i].time;
        const GpsSample& fix = std::get<GpsSample>(*wrong[i].sample);
        EXPECT_EQ(fix.faulty, inside);
        EXPECT_EQ(fix.x, inside ? 0.0 : 2.0 * quiet[i].time);
    }
}

TEST(Gyro, ReportsMeanRateOffsetAndNoise) {
    Sensors sensors(scenario("[gyro]\nrate_hz = 10\nnoise_deg_s = 0.5\noffset_deg_s = -3\n"), 3);
    double sum = 0, squares = 0;
    const std::vector<Taken> samples = take(sensors, 2000);
    for (const Taken& t : samples) {
        const double rate = to_degrees(std::get<GyroSample>(*t.sample).rate);
        sum += rate;
        squares += rate * rate;
    }
    const double n = static_cast<double>(samples.size());
    EXPECT_NEAR(sum / n, to_degrees(0.1) - 3, 0.02);
    EXPECT_NEAR(std::sqrt(squares / n - sum / n * sum / n), 0.5, 0.01);
}

TEST(Gyro, OffsetWandersWithTheSquareRootOfTime) {
    double squares = 0;
    for (std::uint64_t seed = 1; seed <= 400; ++seed) {
        Sensors sensors(scenario("[gyro]\nrate_hz = 4\noffset_walk_deg_s = 0.1\n"), seed);
        take(sensors, 25);
        const double offset = to_degrees(sensors.gyro_offset());
        squares += offset * offset;
    }
    EXPECT_NEAR(std::sqrt(squares / 400), 0.1 * std::sqrt(25), 0.06);
}

TEST(Scanner, SeesExactlyWhatIsInRangeAndInView) {
    Sensors sensors(scenario("[beacons]\nrate_hz = 1\nrange_m = 5 30\nrange_noise_m = 0\nbearing_noise_deg = 0\n"
                             "field_of_view_deg = 180\n"
                             "at = 0 20\nat = 3 0\nat = 40 0\nat = 25 0\nat = -10 0\nat = 10 -10\n"), 1);
    const Sample sample = *sensors.take(VehicleState{});
    const ScanSample& scan = std::get<ScanSample>(sample);
    // From right to left: 6 at -45 degrees, 4 ahead, 1 at 90 degrees. 2 is too near, 3 too far, 5 behind.
    EXPECT_EQ(scan.true_beacons, (std::vector<std::size_t>{6, 4, 1}));
    EXPECT_NEAR(scan.detections[0].bearing, -pi / 4, 1e-12);
    EXPECT_NEAR(scan.detections[0].range, std::hypot(10, 10), 1e-12);
    EXPECT_EQ(scan.detections[0].beacon, 6u);
}

TEST(Scanner, BearingsAreRelativeToTheHeadingAndWrapped) {
    Sensors sensors(scenario("[beacons]\nrange_noise_m = 0\nbearing_noise_deg = 0\nat = -20 -1\n"), 1);
    VehicleState truth;
    truth.heading = to_radians(170);
    const Sample sample = *sensors.take(truth);
    const Detection seen = std::get<ScanSample>(sample).detections.at(0);
    EXPECT_NEAR(seen.bearing, wrap_angle(std::atan2(-1, -20) - truth.heading), 1e-12);
    EXPECT_NEAR(to_degrees(seen.bearing), 12.86, 0.01);
}

TEST(Scanner, DropsNoisyRangesBelowZeroInsteadOfFoldingThem) {
    // The beacon is 0.5 m away and the noise is 1 m, so 31 % of the ranges would be negative.
    Sensors sensors(scenario("[beacons]\nrate_hz = 1\nrange_m = 0 10\nrange_noise_m = 1\nat = 0.5 0\n"), 1);
    int seen = 0;
    int small = 0;
    for (const Taken& t : take(sensors, 19'999, [](double) { return VehicleState{}; })) {
        for (const Detection& d : std::get<ScanSample>(*t.sample).detections) {
            ASSERT_GT(d.range, 0);
            ++seen;
            small += d.range < 0.5 ? 1 : 0;
        }
    }
    EXPECT_NEAR(seen / 20'000.0, 0.6915, 0.01) << "P(0.5 + noise > 0)";
    EXPECT_NEAR(small / 20'000.0, 0.1915, 0.01) << "P(0 < 0.5 + noise < 0.5); folding would give 0.34";
}

TEST(Scanner, MissesAndFalseDetections) {
    const std::string text = "[beacons]\nrate_hz = 1\nrange_m = 1 50\nmiss_probability = 0.3\nfalse_detections = 0.5\n"
                             "at = 20 0\nat = 0 20\nidentity = ";
    for (const bool identity : {true, false}) {
        Sensors sensors(scenario(text + (identity ? "yes" : "no")), 5);
        std::map<std::size_t, int> real;
        int false_ones = 0;
        int unknown = 0;
        for (const Taken& t : take(sensors, 9'999, [](double) { return VehicleState{}; })) {
            const ScanSample& scan = std::get<ScanSample>(*t.sample);
            for (std::size_t i = 0; i < scan.detections.size(); ++i) {
                const Detection& d = scan.detections[i];
                if (i > 0) {
                    EXPECT_GE(d.bearing, scan.detections[i - 1].bearing);
                }
                if (scan.true_beacons[i] == 0) {
                    ++false_ones;
                    unknown += d.beacon > 2 ? 1 : 0;
                    EXPECT_GE(d.range, 1);
                    EXPECT_LE(d.range, 50);
                } else {
                    ++real[scan.true_beacons[i]];
                    if (identity) {
                        EXPECT_EQ(d.beacon, scan.true_beacons[i]);
                    }
                }
                if (!identity) {
                    EXPECT_EQ(d.beacon, 0u) << "the scanner must not give away what it does not know";
                }
            }
        }
        EXPECT_NEAR(real[1] / 10'000.0, 0.7, 0.02);
        EXPECT_NEAR(real[2] / 10'000.0, 0.7, 0.02);
        EXPECT_NEAR(false_ones / 10'000.0, 0.5, 0.03);
        if (identity) {
            EXPECT_NEAR(unknown, false_ones / 2, false_ones / 10);
        }
    }
}

TEST(Scanner, RandomBeaconsLieInTheirSquareAndFollowTheSeed) {
    const Scenario s = scenario("[beacons]\nrandom = 500 20 100 -50\nat = 1 2\n");
    const Sensors one(s, 1), same(s, 1), other(s, 2);
    ASSERT_EQ(one.beacons().size(), 501u);
    EXPECT_EQ(one.beacons()[0].x, 1) << "fixed beacons come first";
    for (std::size_t i = 1; i < 501; ++i) {
        EXPECT_LE(std::abs(one.beacons()[i].x - 100), 20);
        EXPECT_LE(std::abs(one.beacons()[i].y + 50), 20);
        EXPECT_EQ(one.beacons()[i].x, same.beacons()[i].x);
        EXPECT_NE(one.beacons()[i].x, other.beacons()[i].x);
    }
}

TEST(Sensors, OneSensorDoesNotChangeTheNumbersOfAnother) {
    const std::string gps = "[gps]\nrate_hz = 1\n";
    const std::string others = "[gyro]\noffset_walk_deg_s = 1\n[beacons]\nrandom = 100 50\nfalse_detections = 1\n";
    Sensors alone(scenario(gps), 7);
    Sensors together(scenario(gps + others), 7);
    Sensors with_faults(scenario(gps + "fault_probability = 0.5\n"), 7);
    const auto fixes = [](Sensors& sensors) {
        std::vector<GpsSample> result;
        for (const Taken& t : take(sensors, 50)) {
            if (t.sample && std::holds_alternative<GpsSample>(*t.sample)) result.push_back(std::get<GpsSample>(*t.sample));
        }
        return result;
    };
    const auto a = fixes(alone), b = fixes(together), c = fixes(with_faults);
    ASSERT_EQ(a.size(), 51u);
    ASSERT_EQ(b.size(), 51u);
    ASSERT_EQ(c.size(), 51u);
    int same = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        EXPECT_EQ(a[i].x, b[i].x);
        EXPECT_EQ(a[i].y, b[i].y);
        if (!c[i].faulty) {
            EXPECT_EQ(a[i].x, c[i].x) << "a fault does not shift the noise of later fixes";
            ++same;
        }
    }
    EXPECT_GT(same, 10);
}

TEST(Sensors, FirstErrorsOfDifferentSensorsAreUnrelated) {
    Sensors sensors(scenario("[gps]\nnoise_m = 1\n[gyro]\nrate_hz = 10\nnoise_deg_s = 1\n"), 1);
    const auto still = [](double) { return VehicleState{}; };
    const std::vector<Taken> samples = take(sensors, 0.1, still);
    ASSERT_EQ(samples.size(), 2u);
    const double gps_error = std::get<GpsSample>(*samples[0].sample).x;
    const double gyro_error = to_degrees(std::get<GyroSample>(*samples[1].sample).rate);
    EXPECT_GT(std::abs(gps_error - gyro_error), 1e-3);
}

}  // namespace
