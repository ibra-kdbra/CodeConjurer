#include "ball.h"

#include <gtest/gtest.h>

#include <cmath>
#include <random>

using namespace pong;

namespace {

constexpr double kStepTime = 1.0 / 240;
constexpr double kPi = 3.14159265358979323846;

Ball ballAt(double x, double y, double vx, double vy) {
    Ball ball;
    ball.x = x;
    ball.y = y;
    ball.vx = vx;
    ball.vy = vy;
    return ball;
}

PaddleWay still(double y) {
    return {y, y};
}

struct Contact {
    double offset;
    double vx; // away from the paddle
    double vy;
};

} // namespace

TEST(Contact, TableOfTheRulesOnBothSides) {
    for (const Contact& expected : {Contact{0, 400, 0}, Contact{17.5, 346.410, 200}, Contact{-35, 200, -346.410},
                                    Contact{35, 200, 346.410}, Contact{-17.5, 346.410, -200}}) {
        for (const Side side : {Side::Left, Side::Right}) {
            const double toPaddle = side == Side::Left ? -1 : 1;
            // Before the hit the ball is slower by the 4 % that the hit adds.
            Ball ball = ballAt(320, 240 + expected.offset, toPaddle * 400 / kSpeedUp, 0);
            const FlightEvents events = fly(ball, still(240), still(240), 0.75);
            EXPECT_EQ(events.hits, 1);
            EXPECT_NEAR(ball.vx, -toPaddle * expected.vx, 0.001) << expected.offset;
            EXPECT_NEAR(ball.vy, expected.vy, 0.001) << expected.offset;
        }
    }
}

TEST(Contact, TheOldDirectionHasNoInfluence) {
    for (const double vy : {-300.0, 0.0, 250.0}) {
        Ball ball = ballAt(100, 240 + 45 * vy / 300, -300, -vy);
        ASSERT_EQ(fly(ball, still(240), still(240), 0.2).hits, 1);
        EXPECT_NEAR(ball.vy, 0, 1e-9);
        EXPECT_NEAR(ball.vx, std::hypot(300, vy) * 1.04, 1e-9);
    }
}

TEST(Contact, NoSpeedCarriesTheBallThroughAPaddle) {
    long contacts = 0;
    for (int speed = 100; speed <= 5000; speed += 100) {
        for (int offset = -35; offset <= 35; ++offset) {
            for (const double toPaddle : {-1.0, 1.0}) {
                // Different distances, so that the contact falls into every part of a step.
                Ball ball = ballAt(320 + offset * 0.37, 240 + offset, toPaddle * speed, 0);
                int hits = 0;
                for (int step = 0; step < 240 * 3 && hits == 0; ++step) {
                    const FlightEvents events = fly(ball, still(240), still(240), kStepTime);
                    ASSERT_FALSE(events.out) << speed << " " << offset;
                    hits += events.hits;
                }
                ASSERT_EQ(hits, 1) << speed << " " << offset;
                ASSERT_LT(ball.vx * toPaddle, 0) << "the ball flies away";
                // Nothing else happens before the ball reaches the other half.
                while ((ball.x - 320) * toPaddle > 0) {
                    ASSERT_EQ(fly(ball, still(240), still(240), kStepTime).hits, 0);
                }
                ++contacts;
            }
        }
    }
    EXPECT_EQ(contacts, 50 * 71 * 2);
}

TEST(Contact, ShallowAndSteepFlightsAgreeWithTheStraightLine) {
    std::mt19937 random(7);
    std::uniform_real_distribution<double> height(5, 475);
    std::uniform_real_distribution<double> angle(-60, 60);
    std::uniform_real_distribution<double> speed(400, 1000);
    int hits = 0;
    int misses = 0;
    for (int i = 0; i < 20000; ++i) {
        const double v = speed(random);
        const double a = angle(random) * kPi / 180;
        const double paddle = 30 + (height(random) - 5) / 470 * 420;
        Ball ball = ballAt(320, height(random), -v * std::cos(a), v * std::sin(a));
        // Followed by a straight line in a field that is mirrored at its edges again and again.
        double line = ball.y + (320 - 55) * std::tan(a);
        while (line < 5 || line > 475) {
            line = line < 5 ? 10 - line : 950 - line;
        }
        if (std::abs(std::abs(line - paddle) - 35) < 1e-6) {
            continue;
        }
        const bool isHit = std::abs(line - paddle) < 35;
        std::optional<Side> out;
        int count = 0;
        for (int step = 0; step < 2000 && !out && count == 0; ++step) {
            const FlightEvents events = fly(ball, still(paddle), still(240), kStepTime);
            out = events.out;
            count += events.hits;
        }
        ASSERT_EQ(count, isHit ? 1 : 0) << i;
        ASSERT_EQ(out.has_value(), !isHit) << i;
        (isHit ? hits : misses) += 1;
    }
    EXPECT_GT(hits, 1000);
    EXPECT_GT(misses, 1000);
}

TEST(Contact, BothEndsOfThePaddle) {
    for (const double sign : {-1.0, 1.0}) {
        Ball touches = ballAt(100, 240 + sign * 35, -400, 0);
        EXPECT_EQ(fly(touches, still(240), still(240), 0.3).hits, 1);
        Ball misses = ballAt(100, 240 + sign * 35.01, -400, 0);
        const FlightEvents events = fly(misses, still(240), still(240), 0.3);
        EXPECT_EQ(events.hits, 0);
        EXPECT_EQ(events.out, Side::Left);
    }
}

TEST(Contact, APaddleThatMovesOntoTheBall) {
    // The ball reaches the paddle after half of the step. There the paddle is half way.
    Ball ball = ballAt(kLeftLine + 1, 300, -480, 0);
    EXPECT_EQ(fly(ball, {200, 340}, still(240), kStepTime).hits, 1);
    EXPECT_NEAR(ball.vy, 480 * 1.04 * std::sin(kPi / 3 * 30 / 35), 1e-6) << "30 units below the middle";

    Ball late = ballAt(kLeftLine + 1, 300, -480, 0);
    EXPECT_EQ(fly(late, {200, 320}, still(240), kStepTime).hits, 0) << "at 260 it does not reach 300";
    EXPECT_TRUE(late.missed);
    // Now the paddle is there, but the ball is already behind its front.
    FlightEvents events;
    for (int step = 0; step < 240 && !events.out; ++step) {
        events = fly(late, {320, 300}, still(240), kStepTime);
        ASSERT_EQ(events.hits, 0);
    }
    EXPECT_EQ(events.out, Side::Left);
}

TEST(Contact, TheSpeedGrowsWithEveryHitUpToItsLimit) {
    Ball ball = ballAt(320, 240, -400, 0);
    double expected = 400;
    for (int hit = 1; hit <= 40; ++hit) {
        while (fly(ball, still(ball.y), still(ball.y), kStepTime).hits == 0) {
        }
        expected = std::min(expected * 1.04, 1000.0);
        ASSERT_NEAR(ball.speed(), expected, 1e-6) << hit;
    }
    EXPECT_DOUBLE_EQ(expected, 1000);
}

TEST(Walls, TheRestOfTheWayIsKept) {
    // The upper side of the ball is at 3 and moves up by 10 units.
    Ball up = ballAt(320, 3 + 5, 0, -10);
    EXPECT_EQ(fly(up, still(240), still(240), 1).walls, 1);
    EXPECT_NEAR(up.y - 5, 7, 1e-9);
    EXPECT_DOUBLE_EQ(up.vy, 10);
    // The same at the lower side.
    Ball down = ballAt(320, 480 - 3 - 5, 0, 10);
    EXPECT_EQ(fly(down, still(240), still(240), 1).walls, 1);
    EXPECT_NEAR(down.y + 5, 473, 1e-9);
    EXPECT_DOUBLE_EQ(down.vy, -10);
}

TEST(Walls, SeveralReflectionsInOneStep) {
    Ball ball = ballAt(320, 240, 0, 470 * 3);
    EXPECT_EQ(fly(ball, still(240), still(240), 1).walls, 3);
    EXPECT_NEAR(ball.y, 240, 1e-6) << "480 - 240, three times the way between the edges";
    EXPECT_NEAR(ball.vy, -470 * 3, 1e-9);
}

TEST(Walls, WallAndPaddleInTheSameStep) {
    // First the wall after a quarter of a second, then the paddle after half a second, then the way back.
    Ball ball = ballAt(kLeftLine + 100, 5 + 50, -200, -200);
    const FlightEvents events = fly(ball, still(kPaddleTop), still(240), 0.75);
    EXPECT_EQ(events.walls, 1);
    EXPECT_EQ(events.hits, 1);
    // It arrives at a height of 55, which is 25 below the middle of the paddle.
    const double angle = kPi / 3 * 25 / 35;
    const double speed = std::hypot(200, 200) * 1.04;
    EXPECT_NEAR(ball.x, kLeftLine + speed * std::cos(angle) * 0.25, 1e-6);
    EXPECT_NEAR(ball.y, 55 + speed * std::sin(angle) * 0.25, 1e-6);

    // Exactly at the same moment: the corner.
    Ball corner = ballAt(kRightLine - 50, 475 - 50, 200, 200);
    const FlightEvents both = fly(corner, still(240), still(450), 0.5);
    // The paddle would send the ball down, where the wall is, so it touches the wall twice.
    EXPECT_EQ(both.walls, 2);
    EXPECT_EQ(both.hits, 1);
    EXPECT_LT(corner.vx, 0);
    EXPECT_LT(corner.vy, 0);
    EXPECT_LE(corner.y, 475);
    EXPECT_GE(corner.y, 5);
}

TEST(Edges, TheBallIsOutWhenNothingOfItIsLeftInTheField) {
    Ball right = ballAt(600, 100, 400, 0);
    EXPECT_FALSE(fly(right, still(240), still(400), 44.9 / 400).out);
    EXPECT_EQ(fly(right, still(240), still(400), 0.2 / 400).out, Side::Right);
    Ball left = ballAt(40, 100, -400, 0);
    EXPECT_FALSE(fly(left, still(400), still(240), 44.9 / 400).out);
    EXPECT_EQ(fly(left, still(400), still(240), 0.2 / 400).out, Side::Left);
}

TEST(Prediction, AgreesWithTheRealFlight) {
    std::mt19937 random(3);
    std::uniform_real_distribution<double> height(5, 475);
    std::uniform_real_distribution<double> up(-900, 900);
    for (int i = 0; i < 2000; ++i) {
        Ball ball = ballAt(500, height(random), -200, up(random));
        const double expected = heightAt(ball, 100);
        ASSERT_GE(expected, 5);
        ASSERT_LE(expected, 475);
        fly(ball, still(240), still(240), 2);
        ASSERT_NEAR(ball.x, 100, 1e-6);
        ASSERT_NEAR(ball.y, expected, 1e-6);
    }
}
