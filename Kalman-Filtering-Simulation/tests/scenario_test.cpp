#include "kfs/scenario.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "kfs/random.hpp"

using namespace kfs;

namespace {

const std::string figure_eight = R"([scenario]
name = figure eight
duration_s = 90
step_s = 0.05

[vehicle]
start = 10 -5 90 0          # x, y, heading in degrees, speed

[gps]
rate_hz = 2
noise_m = 2.5
fault_probability = 0.03
fault_kind = jump
fault_size_m = 80
outage = 40 60 25           # circle: x, y, radius. May be repeated

[gyro]
rate_hz = 20
noise_deg_s = 0.05
offset_deg_s = 1.5

[beacons]
rate_hz = 5
range_m = 2 80              # smallest, largest
range_noise_m = 0.5
bearing_noise_deg = 1
identity = no
random = 60 150             # number, half width of the square in which they lie
at = 12 40                  # one beacon at a fixed place. May be repeated

[course]
goto 10 60 6
turn 180 4
goto -40 20 -2
stop 5
)";

TEST(Scenario, ReadsEveryPartOfAFile) {
    const Scenario s = parse_scenario(figure_eight, "eight.txt");
    EXPECT_EQ(s.name, "figure eight");
    EXPECT_EQ(s.steps(), 1800);
    EXPECT_EQ(s.vehicle.start.x, 10);
    EXPECT_EQ(s.vehicle.start.y, -5);
    EXPECT_EQ(s.vehicle.start.heading_deg, 90);
    ASSERT_TRUE(s.gps && s.gyro && s.beacons);
    EXPECT_EQ(s.gps->rate_hz, 2);
    EXPECT_EQ(s.gps->fault_size_m, 80);
    ASSERT_EQ(s.gps->outages.size(), 1u);
    EXPECT_EQ(s.gps->outages[0].radius, 25);
    EXPECT_EQ(s.gyro->offset_deg_s, 1.5);
    EXPECT_FALSE(s.beacons->identity);
    EXPECT_EQ(s.beacons->min_range_m, 2);
    EXPECT_EQ(s.beacons->random_count, 60u);
    ASSERT_EQ(s.beacons->fixed.size(), 1u);
    EXPECT_EQ(s.beacons->fixed[0].y, 40);
    ASSERT_EQ(s.course.size(), 4u);
    EXPECT_EQ(s.course[1].kind, Order::Kind::turn);
    EXPECT_EQ(s.course[1].heading_deg, 180);
    EXPECT_EQ(s.course[2].speed, -2);
    EXPECT_EQ(s.course[3].seconds, 5);
}

TEST(Scenario, AMissingSectionSwitchesTheSensorOff) {
    const Scenario s = parse_scenario("", "empty");
    EXPECT_FALSE(s.gps);
    EXPECT_FALSE(s.gyro);
    EXPECT_FALSE(s.beacons);
    EXPECT_EQ(s.steps(), 600);
    EXPECT_TRUE(parse_scenario("[gps]", "x").gps) << "an empty section means the defaults";
}

TEST(Scenario, AcceptsForeignLineEndsAndByteOrderMark) {
    std::string windows = "\xEF\xBB\xBF";
    for (const char c : figure_eight) windows += c == '\n' ? std::string("\r\n") : std::string(1, c);
    windows.resize(windows.size() - 2);  // no line end after the last line
    const Scenario s = parse_scenario(windows, "windows");
    EXPECT_EQ(s.name, "figure eight");
    EXPECT_EQ(s.course.size(), 4u);
}

TEST(Scenario, StepCountIsRoundedOnce) {
    EXPECT_EQ(parse_scenario("[scenario]\nduration_s = 120\nstep_s = 0.1", "x").steps(), 1200);
    EXPECT_EQ(parse_scenario("[scenario]\nduration_s = 0.3\nstep_s = 0.1", "x").steps(), 3);
    EXPECT_EQ(parse_scenario("[scenario]\nduration_s = 1\nstep_s = 0.3", "x").steps(), 3);
}

struct Mistake {
    const char* text;
    const char* message;  // part of it
};

void PrintTo(const Mistake& mistake, std::ostream* out) { *out << testing::PrintToString(mistake.text); }

class ScenarioMistakes : public testing::TestWithParam<Mistake> {};

TEST_P(ScenarioMistakes, AreReportedWithFileLineAndReason) {
    try {
        parse_scenario(GetParam().text, "my.txt");
        FAIL() << "accepted: " << GetParam().text;
    } catch (const ScenarioError& error) {
        EXPECT_NE(std::string(error.what()).find(GetParam().message), std::string::npos)
            << error.what() << "\nshould contain: " << GetParam().message;
        EXPECT_EQ(std::string(error.what()).find("my.txt:"), 0u) << error.what();
    }
}

INSTANTIATE_TEST_SUITE_P(
    All, ScenarioMistakes,
    testing::Values(
        Mistake{"\n[radar]\n", "my.txt:2: unknown section 'radar'"},
        Mistake{"[gps\n", "my.txt:1: the section name does not end with ']'"},
        Mistake{"rate_hz = 1\n", "my.txt:1: expected a section"},
        Mistake{"[gps]\ncolour = 1\n", "my.txt:2: unknown key 'colour' in [gps]"},
        Mistake{"[gps]\nrate_hz\n", "my.txt:2: expected 'key = value'"},
        Mistake{"[gps]\nrate_hz =\n", "my.txt:2: missing value"},
        Mistake{"[gps]\noutage = 1 2\n", "my.txt:2: missing value: radius"},
        Mistake{"[gps]\nrate_hz = 1 2\n", "my.txt:2: unexpected '2'"},
        Mistake{"[gps]\nrate_hz = 1x\n", "my.txt:2: rate must be a finite number, not '1x'"},
        Mistake{"[gps]\nrate_hz = nan\n", "finite number"},
        Mistake{"[gps]\nnoise_m = inf\n", "finite number"},
        Mistake{"[gps]\nnoise_m = 1e999\n", "finite number"},
        Mistake{"[gps]\nnoise_m = 1,5\n", "finite number"},
        Mistake{"[gps]\nnoise_m = -1\n", "my.txt:2: noise must be from 0"},
        Mistake{"[gps]\nrate_hz = -1\n", "my.txt:2: rate must be from 0"},
        Mistake{"[gps]\nrate_hz = 0\n", "my.txt:2: the rate must be greater than 0"},
        Mistake{"[gps]\nrate_hz = 1001\n", "from 0 to 1000"},
        Mistake{"[gyro]\nrate_hz = 1e-300\n", "my.txt:2: the rate must be at least 1e-06"},
        Mistake{"[filter]\nstart_sd = 1 1e-300 1\n", "my.txt:2: heading sd must be at least 1e-06"},
        Mistake{"[gps]\nrate_hz = 1\nrate_hz = 2\n", "my.txt:3: the key 'rate_hz' is given twice"},
        Mistake{"[gps]\nfault_probability = 1.5\n", "from 0 to 1"},
        Mistake{"[gps]\nfault_kind = strange\n", "one of jump, origin, stuck, not 'strange'"},
        Mistake{"[gps]\noutage = 1 2 -3\n", "radius must be from 0"},
        Mistake{"[gyro]\nnoise_deg_s = -0.1\n", "noise must be from 0"},
        Mistake{"[gyro]\nrate_hz = -5\n", "rate must be from 0"},
        Mistake{"[beacons]\nrange_m = 90 10\n", "my.txt:2: the smallest range is larger than the largest"},
        Mistake{"[beacons]\nrange_noise_m = -1\n", "range noise must be from 0"},
        Mistake{"[beacons]\nbearing_noise_deg = -1\n", "bearing noise must be from 0"},
        Mistake{"[beacons]\nmiss_probability = -0.1\n", "from 0 to 1"},
        Mistake{"[beacons]\nidentity = maybe\n", "one of no, yes"},
        Mistake{"[beacons]\nfield_of_view_deg = 400\n", "from 0 to 360"},
        Mistake{"[beacons]\nrandom = 2.5 10\n", "must be a whole number"},
        Mistake{"[beacons]\nrandom = 10001 10\n", "from 0 to 10000"},
        Mistake{"[beacons]\nrandom = 10000 10\nat = 1 1\n", "my.txt:3: more than 10000 beacons"},
        Mistake{"[scenario]\nduration_s = 0\n", "duration must be greater than 0"},
        Mistake{"[scenario]\nduration_s = -3\n", "duration must be from 0"},
        Mistake{"[scenario]\nstep_s = 0\n", "step must be greater than 0"},
        Mistake{"[scenario]\nduration_s = 1000000\nstep_s = 0.01\n", "more than 1e+07 steps"},
        Mistake{"[scenario]\nduration_s = 1\nstep_s = 3\n", "shorter than one step"},
        Mistake{"[scenario]\nduration_s = 1e6\nstep_s = 1e6\n[gyro]\nrate_hz = 10\n", "measurements in one step"},
        Mistake{"[scenario]\nstep_s = 1\n[beacons]\nrate_hz = 1000\nrandom = 1001 9\n", "measurements in one step"},
        Mistake{"[scenario]\nname =\n", "the name must have"},
        Mistake{"[scenario]\nname = a\x01z\n", "control character"},
        Mistake{"[vehicle]\nstart = 0 0 0 50\n", "start speed is above max_speed"},
        Mistake{"[vehicle]\nwheelbase_m = 0\n", "wheelbase must be from 0.1"},
        Mistake{"[filter]\ngate_probability = 1\n", "between 0 and 1"},
        Mistake{"[filter]\ntravel = sideways\n", "one of forward, backward"},
        Mistake{"[filter]\nstart_pose = 0 0 0 0\n", "needs start_sd"},
        Mistake{"[filter]\nspeed_noise = 0\n", "speed noise must be greater than 0"},
        Mistake{"[course]\nfly 1 2 3\n", "my.txt:2: unknown order 'fly'"},
        Mistake{"[course]\ngoto 1 2\n", "my.txt:2: missing value: speed"},
        Mistake{"[course]\ngoto 1 2 3 4\n", "my.txt:2: unexpected '4'"},
        Mistake{"[course]\ngoto 1 2 0\n", "my.txt:2: this order needs a speed other than 0"},
        Mistake{"[course]\nturn 90 0\n", "needs a speed other than 0"},
        Mistake{"[course]\nhold -1 3\n", "seconds must be from 0"},
        Mistake{"[course]\n\nhold 1 30\n", "my.txt:3: the speed is above max_speed (15)"}));

TEST(Scenario, LimitsProtectTheMachine) {
    EXPECT_THROW(parse_scenario(std::string(max_file_bytes + 1, ' '), "x"), ScenarioError);
    EXPECT_NO_THROW(parse_scenario(std::string(max_file_bytes, ' '), "x"));
    std::string orders = "[course]\n";
    for (std::size_t i = 0; i < max_orders; ++i) orders += "stop 1\n";
    EXPECT_EQ(parse_scenario(orders, "x").course.size(), max_orders);
    EXPECT_THROW(parse_scenario(orders + "stop 1\n", "x"), ScenarioError);
    std::string outages = "[gps]\n";
    for (std::size_t i = 0; i <= max_outages; ++i) outages += "outage = 1 1 1\n";
    EXPECT_THROW(parse_scenario(outages, "x"), ScenarioError);
}

TEST(Scenario, MessagesContainNoControlCharacters) {
    try {
        parse_scenario("[gps]\n\x1b[31m = 1\n", "x");
        FAIL();
    } catch (const ScenarioError& error) {
        for (const char c : std::string(error.what())) EXPECT_GE(static_cast<unsigned char>(c), 32);
    }
}

/// Random garbage must lead to a scenario or to a ScenarioError, to nothing else. Most useful with sanitizers.
TEST(Scenario, SurvivesGarbage) {
    Random random(1, Stream::beacon_map);
    std::string source = figure_eight;
    for (const BuiltinScenario& b : builtin_scenarios()) source += b.text;
    int accepted = 0;
    for (int round = 0; round < 3000; ++round) {
        std::string text;
        if (round % 3 == 0) {
            for (std::uint64_t left = random.below(300); left > 0; --left) text += static_cast<char>(random.below(256));
        } else {
            // Parts of real files, with some bytes changed, removed or doubled.
            text = source.substr(random.below(source.size()), random.below(800));
            for (std::uint64_t left = random.below(6); left > 0 && !text.empty(); --left) {
                const std::size_t at = random.below(text.size());
                switch (random.below(3)) {
                    case 0: text[at] = static_cast<char>(random.below(256)); break;
                    case 1: text.erase(at, 1 + random.below(20)); break;
                    default: text.insert(at, text.substr(at, random.below(40))); break;
                }
            }
        }
        try {
            parse_scenario(text, "garbage");
            ++accepted;
        } catch (const ScenarioError&) {
        }
    }
    EXPECT_GT(accepted, 0);
    EXPECT_LT(accepted, 3000);
}

TEST(BuiltinScenarios, KeepTheMeaningOfTheNumberKeys) {
    const std::vector<BuiltinScenario>& all = builtin_scenarios();
    ASSERT_EQ(all.size(), 10u);
    std::vector<Scenario> s;
    for (const BuiltinScenario& b : all) {
        s.push_back(parse_scenario(b.text, b.name));
        EXPECT_TRUE(s.back().gps && s.back().gyro) << b.name;
        EXPECT_GE(s.back().duration_s, 120) << b.name;
    }
    const auto straight = [](const Scenario& x) {
        return x.course.size() == 1 && x.course[0].kind == Order::Kind::hold &&
               x.course[0].speed == x.vehicle.start.speed;
    };
    EXPECT_TRUE(straight(s[0]));
    EXPECT_TRUE(s[0].vehicle.start.x == 0 && s[0].vehicle.start.y == 0);
    EXPECT_TRUE(straight(s[1]));
    EXPECT_GT(std::abs(s[1].vehicle.start.x) + std::abs(s[1].vehicle.start.y), 1000);
    for (const Order& order : s[2].course) EXPECT_EQ(order.speed, s[2].vehicle.start.speed);
    EXPECT_GT(s[2].course.size(), 5u);
    EXPECT_EQ(s[3].vehicle.start.speed, 0);
    for (std::size_t i = 0; i < 4; ++i) {
        EXPECT_FALSE(s[i].beacons);
        ASSERT_TRUE(s[i + 4].beacons);
        EXPECT_TRUE(s[i + 4].beacons->identity);
        EXPECT_EQ(s[i].course.size(), s[i + 4].course.size());
    }
    for (const std::size_t i : {std::size_t{8}, std::size_t{9}}) {
        EXPECT_TRUE(std::any_of(s[i].course.begin(), s[i].course.end(), [](const Order& o) { return o.speed < 0; }));
        EXPECT_NE(s[i].gyro->offset_deg_s, 0);
        EXPECT_GT(s[i].gps->fault_probability, 0);
        EXPECT_FALSE(s[i].gps->outages.empty());
        EXPECT_EQ(s[i].beacons->identity, i == 8);
    }
}

}  // namespace
