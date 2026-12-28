#include "common/errors.hpp"
#include "common/text.hpp"
#include "structural/decorator.hpp"
#include "structural/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace {

using namespace patterns::decorator;
using patterns::InputError;
using support::contains;
using support::message_of;

using Level = std::optional<long long>;
using Levels = std::vector<Level>;
constexpr std::nullopt_t gap = std::nullopt;

SeriesPtr gauge(const Levels& levels) { return std::make_unique<Gauge>(levels); }

/// The levels that come out of the stages, the first one next to the gauge.
Levels through(const std::vector<std::string>& stages, const Levels& levels) {
    SeriesPtr series = gauge(levels);
    for (const std::string& stage : stages) series = around(std::move(series), stage);
    Levels result;
    for (const Reading& reading : all_of(*series)) result.push_back(reading.level);
    return result;
}

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "decorator"});
    return support::run({patterns::structural_lessons()}, arguments);
}

TEST(DecoratorTest, TheGaugeAlone) {
    Gauge series({7, gap, -3});
    for (int hour = 0; hour < 3; ++hour) {
        const auto reading = series.next();
        ASSERT_TRUE(reading);
        EXPECT_EQ(reading->hour, hour);
        EXPECT_EQ(reading->level, (Levels{7, gap, -3}[static_cast<std::size_t>(hour)]));
    }
    EXPECT_FALSE(series.next());
    EXPECT_FALSE(series.next());
    EXPECT_FALSE(Gauge({}).next());
    EXPECT_THROW(Gauge({largest + 1}), std::invalid_argument);
    EXPECT_THROW(Gauge({0, -largest - 1}), std::invalid_argument);
}

TEST(DecoratorTest, Shift) {
    EXPECT_EQ(through({"shift 5"}, {1, gap, -7}), (Levels{6, gap, -2}));
    EXPECT_EQ(through({"shift -5"}, {1, gap, -7}), (Levels{-4, gap, -12}));
}

TEST(DecoratorTest, Clamp) {
    EXPECT_EQ(through({"clamp 0..300"}, {-1, 0, 1, gap, 299, 300, 301}), (Levels{0, 0, 1, gap, 299, 300, 300}));
    EXPECT_EQ(through({"clamp -5..-5"}, {-6, 0}), (Levels{-5, -5}));
}

TEST(DecoratorTest, RoundTakesTheNearestStepAndAHalfGoesUp) {
    EXPECT_EQ(through({"round 10"}, {0, 4, 5, 14, 15, gap, 999}), (Levels{0, 0, 10, 10, 20, gap, 1000}));
    EXPECT_EQ(through({"round 10"}, {-4, -5, -6, -14, -15, -16}), (Levels{0, 0, -10, -10, -10, -20}));
    EXPECT_EQ(through({"round 3"}, {-3, -2, -1, 0, 1, 2, 3}), (Levels{-3, -3, 0, 0, 0, 3, 3}));
    EXPECT_EQ(through({"round 1"}, {-3, 7}), (Levels{-3, 7}));
    // A whole number of steps can be added before or after.
    const Levels levels = {-25, -15, -5, 5, 15, 25};
    EXPECT_EQ(through({"round 10", "shift 20"}, levels), through({"shift 20", "round 10"}, levels));
}

TEST(DecoratorTest, SmoothAveragesWhatThereIsAtTheBeginning) {
    EXPECT_EQ(through({"smooth 3"}, {10, 20, 60, 10, 20}), (Levels{10, 15, 30, 30, 30}));
    EXPECT_EQ(through({"smooth 1"}, {10, 20, gap, 60}), (Levels{10, 20, gap, 60}));
    EXPECT_EQ(through({"smooth 1000"}, {10, 20, 60}), (Levels{10, 15, 30}));
    EXPECT_EQ(through({"smooth 2"}, {1, 2, -2, -3}), (Levels{1, 2, 0, -2}));  // 1.5 and -2.5 go up
}

TEST(DecoratorTest, SmoothDoesNotFillGapsAndForgetsWhatIsBehindThem) {
    EXPECT_EQ(through({"smooth 3"}, {10, gap, 20, 40}), (Levels{10, gap, 15, 30}));
    EXPECT_EQ(through({"smooth 3"}, {10, gap, gap, 40}), (Levels{10, gap, gap, 40}));
    EXPECT_EQ(through({"smooth 3"}, {gap, gap, gap, gap, 8}), (Levels{gap, gap, gap, gap, 8}));
}

TEST(DecoratorTest, ChangesKeepsTheHours) {
    Changes series(gauge({5, 5, 6, gap, gap, 6, 6, 5}));
    std::vector<int> hours;
    Levels levels;
    for (const Reading& reading : all_of(series)) {
        hours.push_back(reading.hour);
        levels.push_back(reading.level);
    }
    EXPECT_EQ(hours, (std::vector<int>{0, 2, 3, 5, 7}));
    EXPECT_EQ(levels, (Levels{5, 6, gap, 6, 5}));
    EXPECT_FALSE(series.next());
    EXPECT_EQ(through({"changes"}, {gap, gap, 1}), (Levels{gap, 1}));  // the first one passes even if it is a gap
}

TEST(DecoratorTest, TheOrderMatters) {
    const Levels levels = {212, 218, 225};
    EXPECT_EQ(through({"round 10", "smooth 3"}, levels), (Levels{210, 215, 220}));
    EXPECT_EQ(through({"smooth 3", "round 10"}, levels), (Levels{210, 220, 220}));
    // An impossible level does less harm if it is caught before it has spread.
    const Levels peak = {100, 990, 100};
    EXPECT_EQ(through({"clamp 0..300", "smooth 3"}, peak), (Levels{100, 200, 167}));
    EXPECT_EQ(through({"smooth 3", "clamp 0..300"}, peak), (Levels{100, 300, 300}));
}

TEST(DecoratorTest, TheSameStageSeveralTimes) {
    EXPECT_EQ(through({"shift 5", "shift 5", "shift -10"}, {1, 2}), (Levels{1, 2}));
    EXPECT_EQ(through({"smooth 2", "smooth 2"}, {0, 8, 16}), (Levels{0, 2, 8}));
}

/// Each stage against a calculation that looks at the whole list at once.
Levels calculated(const std::string& name, long long number, const Levels& levels) {
    Levels result;
    for (std::size_t i = 0; i < levels.size(); ++i) {
        if (name == "changes") {
            if (i == 0 || levels[i] != levels[i - 1]) result.push_back(levels[i]);
            continue;
        }
        if (!levels[i]) {
            result.push_back(gap);
        } else if (name == "shift") {
            result.push_back(*levels[i] + number);
        } else if (name == "clamp") {
            result.push_back(std::max(-number, std::min(number, *levels[i])));
        } else if (name == "round") {
            const double steps = std::floor(static_cast<double>(*levels[i]) / static_cast<double>(number) + 0.5);
            result.push_back(static_cast<long long>(steps) * number);
        } else {
            double sum = 0;
            int count = 0;
            for (std::size_t j = i + 1; j > 0 && i + 1 - j < static_cast<std::size_t>(number); --j) {
                if (!levels[j - 1]) continue;
                sum += static_cast<double>(*levels[j - 1]);
                ++count;
            }
            result.push_back(static_cast<long long>(std::floor(sum / count + 0.5)));
        }
    }
    return result;
}

TEST(DecoratorTest, RandomStagesOnRandomLevels) {
    std::mt19937 random(9);
    const auto below = [&random](unsigned limit) { return static_cast<long long>(random() % limit); };
    for (int round = 0; round < 500; ++round) {
        Levels levels;
        for (long long i = below(30); i > 0; --i) levels.push_back(below(5) == 0 ? gap : Level(below(61) - 30));
        std::vector<std::string> stages;
        Levels expected = levels;
        for (long long i = below(6); i > 0; --i) {
            const char* const name = std::vector<const char*>{"shift", "clamp", "smooth", "round",
                                                              "changes"}[static_cast<std::size_t>(below(5))];
            const long long number = 1 + below(8);
            const std::string text = std::to_string(number);
            stages.push_back(name);
            if (stages.back() == "clamp") {
                stages.back() += " -" + text + ".." + text;
            } else if (stages.back() != "changes") {
                stages.back() += " " + text;
            }
            expected = calculated(name, number, expected);
        }
        ASSERT_EQ(through(stages, levels), expected) << patterns::text::joined(stages);
    }
}

TEST(DecoratorTest, ManyStagesAndTheLargestNumbers) {
    SeriesPtr series = gauge({largest, -largest});
    for (int i = 0; i < 1000; ++i) series = std::make_unique<Shift>(std::move(series), largest);
    series = std::make_unique<Smooth>(std::move(series), largest);
    series = std::make_unique<Round>(std::move(series), largest);
    EXPECT_EQ(series->next()->level, 1001 * largest);
    EXPECT_EQ(series->next()->level, 1000 * largest);
    EXPECT_FALSE(series->next());
}

/// Breaks down at its second reading.
struct Broken : Series {
    std::optional<Reading> next() override {
        if (++calls == 2) throw std::runtime_error("no connection");
        return Reading{calls, 10 * calls};
    }
    int calls = 0;
};

TEST(DecoratorTest, AStageGoesOnAfterAnExceptionFromInside) {
    Smooth series(std::make_unique<Broken>(), 2);
    EXPECT_EQ(series.next()->level, 10);
    EXPECT_THROW(series.next(), std::runtime_error);
    EXPECT_EQ(series.next()->level, 20);  // the mean of 10 and 30
}

TEST(DecoratorTest, WrongStages) {
    for (const char* stage : {"", "shift", "shift x", "shift 5 5", "shift 5.5", "Shift 5", "clamp", "clamp 5",
                              "clamp 5..", "clamp ..5", "clamp 1..2..3", "smooth", "round", "changes 3", "filter 3"}) {
        const std::string message = message_of<InputError>([&] { around(gauge({}), stage); });
        EXPECT_TRUE(contains(message, " is no stage; there are \"changes\"")) << stage << ": " << message;
    }
    const std::pair<const char*, const char*> cases[] = {
        {"shift 1000001", "the number of shift has to lie between -1000000 and 1000000, not at 1000001"},
        {"shift -1000001", "the number of shift"},
        {"smooth 0", "the number of smooth has to lie between 1 and 1000000, not at 0"},
        {"smooth 1000001", "the number of smooth"},
        {"round 0", "the number of round has to lie between 1 and"},
        {"round -10", "the number of round"},
        {"clamp 0..1000001", "a limit of clamp"},
        {"clamp -1000001..0", "a limit of clamp"},
        {"clamp 5..1", "clamp needs the lower limit first, not 5..1"},
    };
    for (const auto& [stage, message] : cases) {
        EXPECT_TRUE(contains(message_of<InputError>([&, text = stage] { around(gauge({}), text); }), message)) << stage;
    }
    EXPECT_THROW(Changes(nullptr), std::invalid_argument);
    EXPECT_THROW(Shift(nullptr, 1), std::invalid_argument);
}

TEST(DecoratorTest, OptionsOfTheScene) {
    EXPECT_EQ(run({"--levels", "7,8, - ,8", "--stages", " shift  5 ,changes"}).out,
              "hour                0   1   2   3\n"
              "gauge               7   8   -   8\n"
              "shift  5, changes  12  13   -  13\n");
    EXPECT_EQ(run({"--levels", "7,7,7", "--stages", "changes"}).out,
              "hour     0  1  2\ngauge    7  7  7\nchanges  7\n");
    EXPECT_EQ(run({"--levels", "", "--stages", ""}).out, "hour\ngauge\n");
    EXPECT_EQ(run({"--levels", "7", "--stages", "shift 5,"}).status, 1);
    EXPECT_EQ(run({"--levels", "7,x"}).err,
              "patterns: level 2: \"x\" is neither - nor a whole number from -1000000 to 1000000\n");
    EXPECT_TRUE(contains(run({"--levels", "7,,8"}).err, "level 2: \"\""));
    EXPECT_TRUE(contains(run({"--levels", "1000001"}).err, "level 1: \"1000001\""));

    std::string list = "shift 1";
    for (int i = 1; i < 20; ++i) list += ",shift 1";
    EXPECT_TRUE(contains(run({"--levels", "7", "--stages", list}).out, " 27\n"));
    EXPECT_TRUE(contains(run({"--levels", "7", "--stages", list + ",shift 1"}).err, "more than 20 stages: 21"));
}

}  // namespace
