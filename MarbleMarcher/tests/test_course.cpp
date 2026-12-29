// The course of a level, the clock between real time and steps, keys and mouse, tricks.
#include <gtest/gtest.h>

#include <cmath>
#include <numeric>

#include "core/course.hpp"
#include "core/display.hpp"
#include "core/pacing.hpp"
#include "level_texts.hpp"
#include "shapes.hpp"

namespace marble {
namespace {

using testing_shapes::Dice;
constexpr Course::Input noInput{};

Course ready(const Level& level) {  // the first step after GO is the next one
    Course course(level, 1, {false, std::nullopt});
    for (int i = 0; i < Course::countdownSteps; ++i) course.step(noInput);
    EXPECT_EQ(course.phase(), Course::Phase::playing);
    return course;
}

Course::Input pressed(int keys, std::uint16_t heading = 0) {
    Course::Input input;
    input.keys = static_cast<std::uint8_t>(keys);
    input.heading = heading;
    return input;
}

// ------------------------------------------------------------------------------------------------ real time

struct Played {
    std::int64_t steps;
    vec3 at;
    bool operator==(const Played&) const = default;
};

// Plays 5 s with pictures at the given distances in time. What the player does depends on the step only.
template <typename Gap>
Played playWith(Gap gap) {
    StepClock clock;
    Course course = ready(testing_levels::moving());
    std::int64_t steps = 0;
    while (steps < 300) {
        for (int due = clock.advance(gap()); due > 0 && steps < 300; --due, ++steps) {
            // Round in circles, away from the flag.
            course.step(pressed(steps / 40 % 2 == 0 ? Steering::back : Steering::right, static_cast<std::uint16_t>(steps * 600)));
        }
    }
    return {course.clock(), course.run().marble().at};
}

TEST(Pacing, TheNumberOfPicturesHasNoInfluence) {
    const auto rate = [](std::int64_t pictures) { return [=] { return StepClock::second / pictures; }; };
    const Played sixty = playWith(rate(60));
    EXPECT_EQ(sixty.steps, 300);
    for (const int pictures : {10, 24, 75, 144, 240, 1000}) EXPECT_EQ(playWith(rate(pictures)), sixty) << pictures;
    Dice dice(14);
    EXPECT_EQ(playWith([&] { return static_cast<std::int64_t>(dice.between(0, 0.3) * 1e9); }), sixty);
}

TEST(Pacing, TheGameRunsInRealTime) {
    for (const std::int64_t pictures : {5, 10, 60, 75, 144, 240}) {
        StepClock clock;
        int steps = 0;
        for (std::int64_t i = 0; i < 20 * pictures; ++i) steps += clock.advance(StepClock::second / pictures);
        EXPECT_NEAR(steps, 1200, 1) << pictures;
    }
}

TEST(Pacing, NothingIsCaughtUpAfterALongGap) {
    StepClock clock;
    EXPECT_EQ(clock.advance(60 * StepClock::second), 15);
    EXPECT_EQ(clock.advance(StepClock::second / 60 + 1), 1);
    EXPECT_EQ(clock.advance(-5 * StepClock::second), 0);  // a clock that was set back
    EXPECT_GE(clock.part(), 0);
    EXPECT_LT(clock.part(), 1);
}

TEST(Pacing, TheResolutionFollowsTheSpeedOfTheCard) {
    for (const double fullPicture : {0.002, 0.02, 0.05, 0.12}) {  // seconds at 100 %
        Resolution resolution;
        for (int i = 0; i < 600; ++i) resolution.measured(fullPicture * std::pow(resolution.percent() / 100.0, 2));
        const int percent = resolution.percent();
        const double needed = fullPicture * std::pow(percent / 100.0, 2);
        EXPECT_LE(needed, Resolution::target * 1.06) << fullPicture;
        if (percent < Resolution::highest) {
            EXPECT_GE(needed, Resolution::target * 0.6) << fullPicture;
        }
        // It does not swing to and fro.
        for (int i = 0; i < 200; ++i) {
            resolution.measured(needed);
            ASSERT_EQ(resolution.percent(), percent);
        }
    }
    Resolution slow;
    for (int i = 0; i < 100; ++i) slow.measured(3.0);
    EXPECT_EQ(slow.percent(), Resolution::lowest);
}

// ------------------------------------------------------------------------------------------- keys and mouse

TEST(Mouse, TheAngleDependsOnTheWayOnly) {
    const auto turned = [](int events, int percent) {
        MouseTurn turn;
        for (int i = 0; i < events; ++i) turn.move(300 / events, -100 / events, percent, false);
        return std::pair(turn.heading(), turn.pitch());
    };
    for (const int percent : {10, 100, 170, 400}) {
        EXPECT_EQ(turned(1, percent), turned(10, percent));
        EXPECT_EQ(turned(1, percent), turned(100, percent));
    }
    // 180 counts are 0.9 rad.
    MouseTurn turn;
    turn.move(180, 0, 100, false);
    EXPECT_NEAR(turn.headingTurns() * 2 * 3.14159265358979, 0.9, 1e-12);
    EXPECT_NEAR(turn.heading() / 65536.0, turn.headingTurns(), 1.0 / 65536);
}

TEST(Mouse, SensitivityAndDirection) {
    MouseTurn normal, fast, inverted;
    normal.move(100, 30, 100, false);
    fast.move(100, 30, 400, false);
    inverted.move(100, 30, 100, true);
    EXPECT_NEAR(fast.headingTurns(), 4 * normal.headingTurns(), 1e-12);
    EXPECT_NEAR(normal.pitch() + inverted.pitch(), 48, 1e-9);
    EXPECT_EQ(normal.heading(), inverted.heading());
    for (int i = 0; i < 100; ++i) normal.move(0, 100, 100, false);
    EXPECT_EQ(normal.pitch(), MouseTurn::highestPitch);
    for (int i = 0; i < 100; ++i) normal.move(0, -100, 100, false);
    EXPECT_EQ(normal.pitch(), MouseTurn::lowestPitch);
}

TEST(Mouse, TurningManyTimesRoundKeepsTheHeadingInRange) {
    MouseTurn turn;
    turn.start(1000);
    EXPECT_EQ(turn.heading(), 1000);
    for (int i = 0; i < 1000; ++i) turn.move(-20000, 0, 400, false);
    const double turns = turn.headingTurns();
    EXPECT_NEAR(turns - std::floor(turns), turn.heading() / 65536.0, 1.0 / 65536);
}

TEST(Keys, BothPlacesOfAnActionCount) {
    const Bindings keys;
    HeldKeys held;
    held.press(place::w);
    EXPECT_EQ(held.steering(keys), Steering::ahead);
    held.press(place::left);
    EXPECT_EQ(held.steering(keys), Steering::ahead | Steering::left);
    held.press(place::up);
    held.release(place::w);
    EXPECT_EQ(held.steering(keys), Steering::ahead | Steering::left);
    held.releaseAll();
    EXPECT_EQ(held.steering(keys), 0);
    EXPECT_FALSE(held.any());
}

TEST(Keys, APlaceBelongsToOneAction) {
    Bindings keys;
    keys.bind(Action::restart, place::w);
    EXPECT_TRUE(keys.uses(Action::restart, place::w));
    EXPECT_FALSE(keys.uses(Action::ahead, place::w));
    EXPECT_TRUE(keys.uses(Action::ahead, place::up));  // the other one stays
    EXPECT_NE(keys, Bindings());
}

// -------------------------------------------------------------------------------------------------- phases

TEST(Course, FlightCountdownRunAndFlag) {
    Course course(testing_levels::plain(), 7, {true, std::nullopt});
    EXPECT_EQ(course.phase(), Course::Phase::flight);
    std::vector<int> counts;
    int steps = 0, go = 0;
    while (course.phase() != Course::Phase::playing) {
        const Course::News news = course.step(pressed(Steering::back));  // keys do nothing yet
        ++steps;
        if (news.count > 0) counts.push_back(news.count);
        if (news.go) go = steps;
        ASSERT_LT(steps, 2000);
    }
    EXPECT_EQ(steps, Course::flightSteps + Course::descentSteps + Course::countdownSteps);
    EXPECT_EQ(go, steps);
    EXPECT_EQ(counts, (std::vector<int>{3, 2, 1}));
    EXPECT_EQ(course.clock(), 0);
    EXPECT_EQ(course.run().marble().at, course.level().start);

    int reached = 0;
    while (course.phase() == Course::Phase::playing) {
        reached += course.step(pressed(Steering::ahead)).reached;
        ASSERT_LT(course.clock(), 600);
    }
    EXPECT_EQ(reached, 1);
    EXPECT_EQ(course.phase(), Course::Phase::won);
    const std::int64_t time = course.clock();
    EXPECT_EQ(course.lastAttempt().result, time);
    EXPECT_EQ(course.lastAttempt().length(), time);
    EXPECT_EQ(course.lastAttempt().levelNumber, 7);
    int over = 0;
    for (int i = 0; i < 2 * Course::wonSteps; ++i) over += course.step(noInput).over;
    EXPECT_EQ(over, 1);
    EXPECT_EQ(course.clock(), time);  // the clock has stopped
    EXPECT_TRUE(course.counts());
}

TEST(Course, TheFlightCanBeSkippedOrHurried) {
    Course::Input skip;
    skip.skip = true;
    Course course(testing_levels::plain(), 1, {true, std::nullopt});
    course.step(skip);
    course.step(skip);
    EXPECT_EQ(course.phase(), Course::Phase::countdown);
    Course hurried(testing_levels::plain(), 1, {true, std::nullopt});
    Course::Input hurry;
    hurry.hurry = true;
    int steps = 0;
    for (; hurried.phase() == Course::Phase::flight; ++steps) hurried.step(hurry);
    EXPECT_EQ(steps, Course::flightSteps / Course::hurry);
}

TEST(Course, FallingRestartsAtOnce) {
    Course course = ready(testing_levels::plain());
    course.step(pressed(Steering::ahead));
    int fallen = 0;
    int steps = 0;
    while (course.phase() == Course::Phase::playing) {
        fallen += course.step(pressed(Steering::back)).fallen;  // away from the flag, over the edge
        ASSERT_LT(++steps, 1200);
    }
    EXPECT_EQ(fallen, 1);
    EXPECT_EQ(course.phase(), Course::Phase::countdown);
    EXPECT_EQ(course.countdown(), 3);
    EXPECT_EQ(course.flash(), 1);
    EXPECT_FALSE(course.lastLossWasCrush());
    EXPECT_EQ(course.attempts(), 2);
    EXPECT_EQ(course.clock(), 0);
    EXPECT_EQ(course.run().marble().at, course.level().start);
    EXPECT_FALSE(course.lastAttempt().result.has_value());
    EXPECT_GT(course.lastAttempt().length(), 60);
}

TEST(Course, BeingCrushedIsReportedOnceAndRestarts) {
    // A slab comes down on the table.
    Course course = ready(readLevel(R"(name = Press
rounds = 1
scale = 1.05
shift = 0 -1.35 0
leaf = 3 0.4 3
rounding = 0
core = table 0 3
radius = 0.2
start = 0 0.2 0
flag = 2.5 0 0
limit = -1
swing_shift = 0 0.9 0
swing_period = 4
)"));
    int crushed = 0;
    for (int i = 0; i < 100; ++i) crushed += course.step(noInput).crushed;
    EXPECT_EQ(crushed, 1);
    EXPECT_TRUE(course.lastLossWasCrush());
    EXPECT_EQ(course.phase(), Course::Phase::countdown);
}

TEST(Course, AfterAPauseTheRunWaitsASecond) {
    Course course = ready(testing_levels::plain());
    for (int i = 0; i < 30; ++i) course.step(pressed(Steering::ahead));
    const vec3 at = course.run().marble().at;
    course.resumeAfterPause();
    EXPECT_EQ(course.countdown(), 1);
    for (int i = 0; i < Course::resumeSteps; ++i) course.step(pressed(Steering::ahead));
    EXPECT_EQ(course.run().marble().at, at);
    EXPECT_EQ(course.clock(), 30);
    EXPECT_EQ(course.countdown(), 0);
    course.step(pressed(Steering::ahead));
    EXPECT_EQ(course.clock(), 31);
}

TEST(Course, TheCameraIsWhereItWasAfterAPause) {
    Course course = ready(testing_levels::plain());
    for (int i = 0; i < 40; ++i) course.step(pressed(Steering::ahead));
    const Course::Looking looking{0.02, 30, 12};
    for (int i = 0; i < 300; ++i) course.picture(1, looking, 160, 90);  // until the camera has its distance
    const Scene before = course.picture(1, looking, 160, 90);
    course.resumeAfterPause();
    const Scene after = course.picture(0.3, looking, 160, 90);
    EXPECT_EQ(before.eye, after.eye);
    EXPECT_EQ(before.viewAhead, after.viewAhead);
}

TEST(Course, TheCameraMovesBackByTimeNotByPictures) {
    const auto distance = [](const Scene& scene) { return length(scene.eye - scene.marbleAt); };
    const Course::Looking close{0, 30, 6}, far{0, 30, 40};
    const auto after = [&](int picturesPerStep) {
        Course course = ready(testing_levels::plain());
        course.picture(0, close, 160, 90);
        course.step(pressed(0));
        course.picture(0, close, 160, 90);
        const double start = distance(course.picture(0, far, 160, 90));
        // Many pictures of the same moment change nothing.
        for (int i = 0; i < 50; ++i) course.picture(0, far, 160, 90);
        EXPECT_NEAR(distance(course.picture(0, far, 160, 90)), start, 1e-12);
        for (int i = 0; i < 40; ++i) {
            course.step(pressed(0));
            for (int k = 1; k <= picturesPerStep; ++k) course.picture((k - 1.0) / picturesPerStep, far, 160, 90);
        }
        return distance(course.picture(0, far, 160, 90)) - start;
    };
    const double once = after(1);
    EXPECT_GT(once, 2 * testing_levels::plain().radius);
    EXPECT_LT(once, 20 * testing_levels::plain().radius);
    EXPECT_NEAR(after(5), once, 0.3 * testing_levels::plain().radius);
}

TEST(Course, PicturesLieBetweenTheSteps) {
    Course course = ready(testing_levels::plain());
    for (int i = 0; i < 40; ++i) course.step(pressed(Steering::ahead));
    const Course::Looking looking;
    const vec3 before = course.run().before().at;
    const vec3 now = course.run().marble().at;
    EXPECT_NEAR(length(course.picture(0.25, looking, 160, 90).marbleAt - mix(before, now, 0.25)), 0, 1e-12);
    EXPECT_EQ(course.clock(), 40);  // drawing changes nothing
    EXPECT_EQ(course.run().marble().at, now);
}

TEST(Course, AWatchedRunIsTheRecordedOne) {
    Course course = ready(testing_levels::plain());
    while (course.phase() == Course::Phase::playing) course.step(pressed(Steering::ahead, 100));
    const Replay run = course.lastAttempt();
    Course watched(testing_levels::plain(), 1, {false, run});
    EXPECT_TRUE(watched.watching());
    int over = 0;
    for (int i = 0; i < 1500 && over == 0; ++i) over += watched.step(pressed(Steering::back)).over;  // the player's keys do nothing
    EXPECT_EQ(over, 1);
    EXPECT_EQ(watched.phase(), Course::Phase::won);
    EXPECT_EQ(watched.clock(), run.result);
    EXPECT_FALSE(watched.counts());

    Replay unfinished = run;
    unfinished.clear();
    unfinished.add({Steering::ahead, 0}, 20);
    Course half(testing_levels::plain(), 1, {false, unfinished});
    over = 0;
    for (int i = 0; i < 400; ++i) over += half.step(noInput).over;
    EXPECT_EQ(over, 1);
    EXPECT_EQ(half.phase(), Course::Phase::watched);
}

TEST(Course, AThousandRestartsNeedNoMoreMemory) {
    Course course = ready(testing_levels::moving());
    std::size_t largest = 0;
    for (int i = 0; i < 1000; ++i) {
        for (int k = 0; k < 5; ++k) course.step(pressed(k % 2, static_cast<std::uint16_t>(k * 100)));
        course.restart();
        for (int k = 0; k < Course::countdownSteps; ++k) course.step(noInput);
        largest = std::max(largest, course.lastAttempt().stretches().size());
    }
    EXPECT_LE(largest, 5u);
    EXPECT_EQ(course.attempts(), 1001);
}

TEST(Course, TheLandscapeStandsStillBeforeGo) {
    const Level level = testing_levels::moving();
    Course course(level, 1, {false, std::nullopt});
    const vec3 p{0, 0.4, 0};
    const real first = course.run().solid().clearance(p);
    for (int i = 0; i < Course::countdownSteps; ++i) {
        course.step(noInput);
        ASSERT_EQ(course.run().solid().clearance(p), first);
    }
    for (int i = 0; i < 30; ++i) course.step(noInput);
    EXPECT_NE(course.run().solid().clearance(p), first);
    // The state depends on the number of steps since GO only.
    EXPECT_EQ(course.run().solid().clearance(p), level.shape.at(30).landscapeDistance(p));
}

// -------------------------------------------------------------------------------------------------- tricks

TEST(Tricks, RunsWithTricksDoNotCount) {
    Course course = ready(testing_levels::plain());
    Tricks tricks;
    tricks.next(Trick::fast);
    course.setTricks(tricks);
    EXPECT_FALSE(course.counts());
    tricks.next(Trick::fast);
    ASSERT_FALSE(tricks.any());
    course.setTricks(tricks);
    EXPECT_FALSE(course.counts());  // it was on during this run
    course.restart();
    EXPECT_TRUE(course.counts());
}

TEST(Tricks, EachOneDoesWhatItsNameSays) {
    const Level level = testing_levels::moving();
    const auto with = [&](Trick trick, int times = 1) {
        Course course = ready(level);
        Tricks tricks;
        for (int i = 0; i < times; ++i) tricks.next(trick);
        EXPECT_TRUE(tricks.on(trick));
        course.setTricks(tricks);
        return course;
    };
    const auto run = [](Course& course, int steps, int keys) {
        for (int i = 0; i < steps; ++i) course.step(pressed(keys));
        return course.run().marble().at;
    };
    Course normal = ready(level);
    const vec3 usual = run(normal, 40, Steering::ahead);

    Course fast = with(Trick::fast);
    EXPECT_LT(run(fast, 20, Steering::ahead).z, run(*std::make_unique<Course>(ready(level)), 20, Steering::ahead).z);
    Course blind = with(Trick::noGoal);
    run(blind, 80, Steering::ahead);
    EXPECT_EQ(blind.phase(), Course::Phase::playing);
    Course frozen = with(Trick::freeze);
    const real before = frozen.run().solid().clearance({0, 0.5, 0});
    run(frozen, 30, 0);
    EXPECT_EQ(frozen.run().solid().clearance({0, 0.5, 0}), before);
    Course big = with(Trick::size);
    EXPECT_NE(big.run().level().radius, level.radius);
    Course painted = with(Trick::colours);
    EXPECT_EQ(run(painted, 40, Steering::ahead), usual);  // colours change nothing else
    Course light = with(Trick::gravity, 3);
    EXPECT_EQ(run(light, 30, 0), level.start);  // without gravity it only floats
    Course centre = with(Trick::planet);
    EXPECT_LT(run(centre, 30, 0).x, level.start.x);

    // Fly away, then let the marble continue there.
    Course flying = with(Trick::fly);
    const vec3 marble = flying.run().marble().at;
    Course::Input input = pressed(Steering::ahead);
    input.looking.pitch = -30;
    for (int i = 0; i < 60; ++i) flying.step(input);
    EXPECT_NEAR(length(flying.run().marble().at - marble), 0, 0.05 * level.radius);
    flying.setTricks(Tricks());
    EXPECT_GT(flying.run().marble().at.y, marble.y + 10 * level.radius);
}

TEST(Tricks, TheWheelChangesTheChosenNumber) {
    Tricks tricks;
    tricks.turnWheel(5);
    EXPECT_EQ(tricks.apply(testing_levels::plain()).shape.scale, testing_levels::plain().shape.scale);  // off
    tricks.next(Trick::numbers);
    tricks.chooseNumber(8);
    tricks.turnWheel(5);
    EXPECT_NEAR(tricks.apply(testing_levels::plain()).shape.leafRound, 0.25, 1e-12);
    tricks.chooseNumber(9);  // does not exist
    EXPECT_EQ(tricks.chosenNumber(), 8);
    for (int i = 0; i < 1000; ++i) tricks.turnWheel(-1000);
    EXPECT_GE(tricks.apply(testing_levels::plain()).shape.leafRound, 0);
    for (int number = 0; number < 9; ++number) {
        tricks.chooseNumber(number);
        for (int i = 0; i < 30; ++i) tricks.turnWheel(1000);
    }
    marble::Run run(testing_levels::plain());
    run.change(tricks.apply(testing_levels::plain()), tricks.feel(), true, false);
    for (int i = 0; i < 100; ++i) run.step({Steering::ahead, 0});
    EXPECT_TRUE(finite(run.marble().at));
}

// -------------------------------------------------------------------------------------------------- display

TEST(Display, TheArrowPointsAtTheFlag) {
    Course course = ready(testing_levels::plain());
    const auto seen = [&](double headingTurns) {
        const Scene scene = course.picture(1, {headingTurns, 24, 14}, 320, 180);
        return towardsFlag(scene);
    };
    EXPECT_GT(seen(0).z, 0);                       // in front
    EXPECT_LT(std::abs(seen(0).x), 0.05);
    EXPECT_GT(seen(-0.25).x, 0.5);                 // looks to the left: the flag is on the right
    EXPECT_LT(seen(0.25).x, -0.5);
    EXPECT_LT(seen(0.5).z, 0);                     // behind
}

}  // namespace
}  // namespace marble
