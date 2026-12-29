// The rolling marble against exact solutions. All lengths are given in marble radii; the marble itself has another
// size, so that a forgotten factor is noticed.
#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "core/marble.hpp"
#include "core/shape.hpp"
#include "core/turns.hpp"
#include "shapes.hpp"

namespace marble {
namespace {

using namespace testing_shapes;

constexpr real r = 0.037;
constexpr Steering ahead{Steering::ahead, 0};
constexpr Steering nothing{0, 0};

struct Table {
    explicit Table(const Surface& surface) {
        world.surface = &surface;
        world.radius = r;
    }
    StepReport steps(int count, const Steering& steering) {
        StepReport last;
        for (int i = 0; i < count; ++i) {
            last = moveMarble(marble, world, steering);
            hits.push_back(last.hit);
        }
        return last;
    }
    World world;
    Marble marble;
    std::vector<real> hits;
};

void near(real value, real expected, real part = 0.02) { EXPECT_NEAR(value, expected, std::abs(expected) * part); }

TEST(Marble, FallsLikeTheExactSolution) {
    Plane deep;
    deep.height = -1e6;
    Table table(deep);
    table.steps(60, nothing);
    near(-table.marble.at.y / r, 8.16);
    near(-table.marble.speed.y / r, 15.55);
    table.steps(60, nothing);
    near(-table.marble.at.y / r, 29.76);
    near(-table.marble.speed.y / r, 27.07);
}

TEST(Marble, RollsLikeTheExactSolution) {
    Plane floor;
    Table table(floor);
    table.marble.at = {0, r, 0};
    table.steps(60, ahead);
    near(-table.marble.at.z / r, 11.90);
    near(-table.marble.speed.z / r, 21.66);
    table.steps(120, ahead);
    near(-table.marble.at.z / r, 77.22);
    near(-table.marble.speed.z / r, 40.07);
    EXPECT_NEAR(table.marble.at.x, 0, 1e-9 * r);
}

TEST(Marble, TwoKeysAreNotFasterThanOne) {
    Plane floor;
    Table table(floor);
    table.marble.at = {0, r, 0};
    table.steps(60, {Steering::ahead | Steering::right, 0});
    const vec3 way = table.marble.at - vec3(0, r, 0);
    near(length(way) / r, 11.90);
    EXPECT_NEAR(way.x, -way.z, 1e-9 * r);
}

TEST(Marble, OppositeKeysCancelEachOther) {
    Plane floor;
    Table table(floor);
    table.marble.at = {0, r, 0};
    table.steps(60, {Steering::ahead | Steering::back | Steering::left | Steering::right, 0});
    EXPECT_NEAR(length(table.marble.at - vec3(0, r, 0)), 0, 1e-6 * r);
}

TEST(Marble, TheCameraDecidesWhereAheadIs) {
    Plane floor;
    for (int eighth = 0; eighth < 8; ++eighth) {
        Table table(floor);
        table.marble.at = {0, r, 0};
        table.steps(60, {Steering::ahead, static_cast<std::uint16_t>(eighth * 8192)});
        const real angle = eighth * pi / 4;
        near(length(table.marble.at - vec3(0, r, 0)) / r, 11.90);
        EXPECT_NEAR(table.marble.at.x / r, std::sin(angle) * 11.90, 0.05);
        EXPECT_NEAR(table.marble.at.z / r, -std::cos(angle) * 11.90, 0.05);
    }
}

TEST(Marble, BouncesWithAFifthOfTheSpeed) {
    Plane floor;
    Table table(floor);
    table.marble.at = {0, 11 * r, 0};
    int contact = 0;
    while (table.hits.empty() || table.hits.back() == 0) {
        table.steps(1, nothing);
        ASSERT_LT(++contact, 200);
    }
    EXPECT_NEAR(contact / 60.0, 1.11, 1.0 / 60);
    near(table.hits.back(), 17.03);
    near(table.marble.speed.y / r, 3.41);
    real highest = 0;
    for (int i = 0; i < 30; ++i) {
        table.steps(1, nothing);
        highest = max(highest, table.marble.at.y / r - 1);
    }
    EXPECT_NEAR(highest, 0.31, 0.01);
}

TEST(Marble, LiesStillForAMinute) {
    Plane floor;
    Table table(floor);
    table.marble.at = {0.3, r, -0.2};
    for (int i = 0; i < 3600; ++i) {
        table.steps(1, nothing);
        ASSERT_LE(length(table.marble.at - vec3(0.3, r, -0.2)), 0.01 * r) << "step " << i;
    }
}

TEST(Marble, StaysInAClosedBall) {
    HollowBall ball;
    ball.radius = 20 * r;
    for (int key = 0; key < 4; ++key) {
        Table table(ball);
        for (int i = 0; i < 3600; ++i) {
            table.steps(1, {static_cast<std::uint8_t>(1 << key), static_cast<std::uint16_t>(i * 97)});
            ASSERT_LE(length(table.marble.at), 19 * r * (1 + 1e-6)) << "step " << i;
        }
    }
}

TEST(Marble, DoesNotPassThroughAThinWallAtAnySpeed) {
    Wall wall;
    wall.thickness = 0.1 * r;
    // 48 is the greatest speed on the ground; the trick for higher speed allows four times as much.
    for (const real speed : {5.0, 48.0, 60.0, 200.0, 1000.0}) {
        for (int phase = 0; phase < 60; ++phase) {
            Table table(wall);
            table.world.feel.gravity = 0;
            table.marble.at = {-(3 + speed * phase / 3600.0) * r, 0, 0};
            table.marble.speed = {speed * r, 0, 0};
            for (int i = 0; i < 120; ++i) {
                table.steps(1, nothing);
                ASSERT_LE(table.marble.at.x, -(1 + 0.05 - 1e-6) * r) << speed << " phase " << phase;
            }
        }
    }
}

TEST(Marble, ARisingFloorLiftsIt) {
    Plane floor;
    floor.climbing = r;  // one radius per second
    Table table(floor);
    table.marble.at = {0, r, 0};
    for (int i = 1; i <= 60; ++i) {
        floor.height = r * i / 60;
        table.steps(1, nothing);
    }
    EXPECT_NEAR(table.marble.at.y, 2 * r, 0.02 * r);
    EXPECT_NEAR(table.marble.speed.y, r, 0.35 * r);  // gravity takes 0.3 per step until the floor comes again
}

TEST(Marble, AFastRisingFloorNeverSwallowsIt) {
    Plane floor;
    floor.climbing = 40 * r;
    Table table(floor);
    table.marble.at = {0, r, 0};
    for (int i = 1; i <= 120; ++i) {
        floor.height = 40 * r * i / 60;
        const StepReport report = table.steps(1, nothing);
        ASSERT_FALSE(report.crushed);
        ASSERT_GE(table.marble.at.y - floor.height, 0.99 * r);
    }
}

TEST(Marble, ClosingPlatesCrushIt) {
    Press press;
    press.speed = r;
    press.floor = -2 * r;
    press.ceiling = 2 * r;
    Table table(press);
    int crushedAt = 0;
    for (int i = 1; i <= 240 && crushedAt == 0; ++i) {
        press.floor = -2 * r + r * i / 60;
        press.ceiling = 2 * r - r * i / 60;
        if (table.steps(1, nothing).crushed) crushedAt = i;
        ASSERT_TRUE(finite(table.marble.at));
    }
    // The gap is two radii wide after one second and gone after two.
    EXPECT_GT(crushedAt, 60);
    EXPECT_LE(crushedAt, 125);
}

TEST(Marble, AWallThatPushesIsNotCrushing) {
    // The plates never come closer than 2.2 radii.
    Press press;
    press.speed = r;
    Table table(press);
    for (int i = 0; i < 600; ++i) {
        const real swing = std::sin(i / 60.0) * 0.8 * r;
        press.floor = -1.1 * r + swing;
        press.ceiling = 1.1 * r + swing;
        press.speed = std::cos(i / 60.0) * 0.8 * r;
        ASSERT_FALSE(table.steps(1, nothing).crushed) << "step " << i;
    }
}

TEST(Goal, AFastMarbleIsRecognisedInEveryPhase) {
    Plane deep;
    deep.height = -1e6;
    Goal goal;
    goal.foot = {0, -3 * r, 0};
    for (const real speed : {48.0, 192.0}) {
        for (int phase = 0; phase < 60; ++phase) {
            Table table(deep);
            table.world.goal = &goal;
            table.world.feel.gravity = 0;
            table.marble.at = {-(20 + speed / 60 * phase / 60.0) * r, 0, 2 * r};
            table.marble.speed = {speed * r, 0, 0};
            int reached = 0;
            for (int i = 0; i < 120 && reached == 0; ++i) {
                if (table.steps(1, nothing).goal) reached = i + 1;
            }
            EXPECT_GT(reached, 0) << speed << " phase " << phase;
        }
    }
}

TEST(Goal, HasTheRightSize) {
    Goal goal;
    goal.foot = {1, 2, 3};
    goal.up = normalize({1, 2, -1});
    const vec3 side = levelled({1, 0, 0}, goal.up);
    const auto at = [&](real beside, real above) { return goal.foot + (side * beside + goal.up * above) * r; };
    const auto touched = [&](const vec3& a, const vec3& b) { return goal.touchedBetween(a, b, r); };
    EXPECT_TRUE(touched(at(2.44, 1), at(2.44, 1)));
    EXPECT_FALSE(touched(at(2.46, 1), at(2.46, 1)));
    EXPECT_TRUE(touched(at(0, 6.99), at(0, 6.99)));
    EXPECT_FALSE(touched(at(0, 7.01), at(0, 7.01)));
    EXPECT_TRUE(touched(at(0, 0.01), at(0, 0.01)));
    EXPECT_FALSE(touched(at(0, -0.01), at(0, -0.01)));
    EXPECT_TRUE(touched(at(-50, 3), at(50, 3)));      // straight through
    EXPECT_TRUE(touched(at(0, -50), at(0, 50)));      // along the pole
    EXPECT_FALSE(touched(at(-50, 7.1), at(50, 7.1)));  // over it
    EXPECT_FALSE(touched(at(-9, 0), at(0, 9.7)));     // slanted, past the upper edge
    EXPECT_TRUE(touched(at(-9, 0), at(0, 7.5)));
}

TEST(Marble, OnAPlanetDownIsTheCentre) {
    Ball planet;
    planet.radius = 0.8;
    Table table(planet);
    table.world.planet = true;
    // From rest on the far side it does not fall off.
    table.marble.at = {0, -(0.8 + r), 0};
    table.steps(600, nothing);
    EXPECT_NEAR(length(table.marble.at - vec3(0, -(0.8 + r), 0)), 0, 0.01 * r);
    // Once around the planet: it stays on the ground and arrives where the way says.
    table.marble = {};
    table.marble.at = {0, 0.8 + r, 0};
    real way = 0;
    for (int i = 0; i < 400; ++i) {
        const vec3 before = table.marble.at;
        table.steps(1, ahead);
        way += length(table.marble.at - before);
        // The marble takes off when it is faster than the first cosmic speed.
        ASSERT_GE(length(table.marble.at), (0.8 + r) * (1 - 1e-9));
        ASSERT_NEAR(table.marble.at.x, 0, 1e-6);  // straight ahead is a great circle
        const real up = dot(table.marble.north, normalize(table.marble.at));
        ASSERT_NEAR(length(table.marble.north), 1, 1e-9);
        ASSERT_LT(std::abs(up), 0.2);
    }
    EXPECT_GT(way, 2 * pi * 0.8);
}

TEST(Marble, SineAndCosineAreExact) {
    for (int i = -4000; i <= 4000; ++i) {
        const real turns = i / 1999.0;
        const SineCosine value = onCircle(turns);
        ASSERT_NEAR(value.sine, std::sin(2 * pi * turns), 1e-14);
        ASSERT_NEAR(value.cosine, std::cos(2 * pi * turns), 1e-14);
    }
    EXPECT_EQ(onCircle(0.25).sine, 1);
    EXPECT_EQ(onCircle(0.25).cosine, 0);
    EXPECT_EQ(onCircle(-0.5).cosine, -1);
}

}  // namespace
}  // namespace marble
