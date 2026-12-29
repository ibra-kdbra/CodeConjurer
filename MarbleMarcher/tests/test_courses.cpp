// What the courses ask of a player: simple ways of playing do not get through, the way turns or leads around something,
// there is something to see on it, the flag stands on the ground and can be seen from the start, and the difficulty
// grows with the level number.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <thread>
#include <vector>

#include "core/replay.hpp"
#include "level_texts.hpp"
#include "tools/judge.hpp"

namespace marble {
namespace {

Replay storedRun(int number) {
    return Replay::readFile(std::string(MARBLE_RUNS) + "/level-" + (number < 10 ? "0" : "") + std::to_string(number) +
                            ".replay");
}

class Courses : public ::testing::TestWithParam<int> {
protected:
    int number() const { return GetParam(); }
    const Level& level() const { return allLevels().at(static_cast<std::size_t>(number() - 1)); }
};

// Holding one or two keys without ever turning the camera is never enough.
TEST_P(Courses, NeedSteering) {
    const auto time = anyStraightPlayer(level());
    EXPECT_FALSE(time.has_value()) << level().name << ": won straight in " << *time << " steps";
}

// Rolling always towards the flag is not enough in the later levels, and earlier it earns bronze at most.
TEST_P(Courses, NeedMoreThanTheDirection) {
    const auto time = greedyPlayer(level());
    if (!time) return;
    EXPECT_LE(number(), 10) << level().name << ": won by heading for the flag in " << *time << " steps";
    EXPECT_GE(*time, level().medals[1]) << level().name;
}

// The stored run is the fastest that a long search has found, so a player needs longer. It turns or leads around
// something, does not wait, and does not end in the abyss at the smallest mistake.
TEST_P(Courses, LeadAroundSomething) {
    const Replay run = storedRun(number());
    const Difficulty difficulty = difficultyOf(level(), run);
    EXPECT_GE(difficulty.seconds, 2.5) << level().name;
    EXPECT_TRUE(difficulty.detour >= 1.4 || (difficulty.turns >= 1 && !difficulty.direct))
        << level().name << ": a straight and free way, detour " << difficulty.detour << ", turns " << difficulty.turns;
    EXPECT_LE(difficulty.falls, 0.75) << level().name;
    const double way = difficulty.detour * length(level().flag - level().start) / level().radius;
    EXPECT_GE(way / difficulty.seconds, 8) << level().name << ": dawdles, radii per second";
    std::int64_t idle = 0;
    for (Replay::Reader reader(run); const auto steering = reader.next();) idle += steering->keys == 0;
    EXPECT_LE(static_cast<double>(idle), 0.1 * difficulty.seconds * stepsPerSecond) << level().name;
    for (std::size_t m = 0; m < 3; ++m) {
        const double factor = m == 0 ? 1.3 : m == 1 ? 2 : 4;
        const double wanted = (static_cast<double>(run.result.value_or(0)) * factor + 30) / 30;
        EXPECT_EQ(level().medals[m], static_cast<int>(std::ceil(wanted - 1e-9)) * 30) << level().name;
    }
}

TEST_P(Courses, ShowWhereTheFlagIs) {
    if (level().planet) {  // there it lies behind the horizon on purpose
        EXPECT_LT(dot(normalize(level().start), normalize(level().flag)), 0.31) << level().name;
        return;
    }
    EXPECT_GE(flagPixels(level()), 70) << level().name;
}

TEST_P(Courses, HaveAFlagOnTheGround) { EXPECT_TRUE(flagStands(level())) << level().name; }

// No bare tables.
TEST_P(Courses, HaveSomethingToSee) { EXPECT_GE(scenery(level(), storedRun(number())), 1.2) << level().name; }

// Details smaller than a pixel fade; they do not turn the ground into noise.
TEST_P(Courses, HaveACalmPicture) { EXPECT_LE(speckle(level()), 18) << level().name; }

INSTANTIATE_TEST_SUITE_P(All, Courses, ::testing::Range(1, static_cast<int>(allLevels().size()) + 1),
                         [](const auto& info) { return "Level" + std::to_string(info.param); });

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const std::size_t half = values.size() / 2;
    return values.size() % 2 == 0 ? (values[half - 1] + values[half]) / 2 : values[half];
}

TEST(CourseOrder, GetsHarder) {
    const int count = static_cast<int>(allLevels().size());
    std::vector<double> numbers(static_cast<std::size_t>(count)), thirds[3];
    std::atomic<int> next{0};
    const auto judge = [&] {
        for (int i = next++; i < count; i = next++) {
            const auto at = static_cast<std::size_t>(i);
            numbers[at] = difficultyOf(allLevels()[at], storedRun(i + 1)).number();
        }
    };
    std::vector<std::thread> helpers;
    for (unsigned i = 1; i < std::min(std::thread::hardware_concurrency(), 8u); ++i) helpers.emplace_back(judge);
    judge();
    for (std::thread& helper : helpers) helper.join();

    int moving[3] = {0, 0, 0};
    for (int i = 0; i < count; ++i) {
        const int third = i * 3 / count;
        thirds[third].push_back(numbers[static_cast<std::size_t>(i)]);
        moving[third] += allLevels()[static_cast<std::size_t>(i)].shape.moves();
    }
    EXPECT_GE(median(thirds[1]), 1.3 * median(thirds[0]));
    EXPECT_GE(median(thirds[2]), 1.2 * median(thirds[1]));

    EXPECT_GE(moving[0] + moving[1] + moving[2], 7);
    EXPECT_GE(moving[1], 2);
    EXPECT_GE(moving[2], 2);

    // Rank correlation of the level number with the difficulty (no two numbers are exactly equal).
    double squares = 0;
    for (int i = 0; i < count; ++i) {
        const auto rank = std::count_if(numbers.begin(), numbers.end(), [&](double other) {
            return other < numbers[static_cast<std::size_t>(i)];
        });
        squares += std::pow(static_cast<double>(rank - i), 2);
    }
    const double correlation = 1 - 6 * squares / (count * (static_cast<double>(count) * count - 1));
    EXPECT_GE(correlation, 0.8);
}

// ------------------------------------------------------------------------- the measures themselves, on known shapes

int turnsOf(const std::vector<vec3>& way) {
    TurnCounter counter;
    for (const vec3& at : way) counter.visit(at, {0, 1, 0}, 0.1);
    return counter.turns();
}

TEST(Judge, CountsTurns) {
    std::vector<vec3> straight, square, circle, crooked;
    for (int i = 0; i < 40; ++i) {
        const int side = i / 10;
        const real along = i % 10, angle = i * 2 * 3.14159265358979 / 40;
        straight.push_back({static_cast<real>(i), 0, 0});
        square.push_back(side == 0 ? vec3(along, 0, 0) : side == 1 ? vec3(10, 0, along) : side == 2 ? vec3(10 - along, 0, 10)
                                                                                                    : vec3(0, 0, 10 - along));
        circle.push_back({10 * std::cos(angle), 0, 10 * std::sin(angle)});
        crooked.push_back({static_cast<real>(i), 0, i % 2 == 0 ? 0.0 : 0.5});
    }
    EXPECT_EQ(turnsOf(straight), 0);
    EXPECT_EQ(turnsOf(square), 3);
    EXPECT_GE(turnsOf(circle), 4);   // little by little
    EXPECT_LE(turnsOf(circle), 6);
    EXPECT_EQ(turnsOf(crooked), 0);
    EXPECT_EQ(turnsOf({{0, 0, 0}, {1, 0, 0}, {1.01, 0, 0.05}, {1.02, 0, -0.05}, {2, 0, 0}}), 0);   // trembling
}

TEST(Judge, KnowsAFlagThatStands) {
    Level level = testing_levels::plain();
    EXPECT_TRUE(flagStands(level));
    level.flag = {1, 0.2, 0};
    EXPECT_FALSE(flagStands(level)) << "in the air";
    level.flag = {4, 0, 0};
    EXPECT_FALSE(flagStands(level)) << "next to the table";
}

TEST(Judge, SeesNothingOnABareTable) {
    const Level level = testing_levels::plain();
    Replay run;
    run.levelSum = level.sum;
    run.add({Steering::ahead, 0}, 60);
    EXPECT_LT(scenery(level, run), 1);
}

}  // namespace
}  // namespace marble
