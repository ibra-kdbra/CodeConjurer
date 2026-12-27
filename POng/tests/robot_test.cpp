#include "robot.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <tuple>

using namespace pong;

namespace {

const std::vector<Level> kLevels{Level::Easy, Level::Normal, Level::Hard};

// Points of the computer among 200, against a player who follows the ball with the keys and hits it with a random part
// of the paddle.
int pointsOfTheComputer(Level level, std::uint64_t seed) {
    Match match(1000, seed);
    Robot robot(level, seed + 100);
    Chance chance(seed + 1000);
    double offset = 0;
    bool wasComing = false;
    while (match.score(Side::Left) + match.score(Side::Right) < 200) {
        if (match.phase() == Match::Phase::Waiting) {
            match.serve();
        }
        const Ball& ball = match.ball();
        const bool isComing = ball.vx > 0;
        if (isComing && !wasComing) {
            offset = chance.between(-34, 34);
        }
        wasComing = isComing;
        const PaddleOrder player{isComing ? ball.y + offset : kMiddle, kPlayerSpeed};
        match.step(robot.decide(&ball), player);
    }
    return match.score(Side::Left);
}

} // namespace

TEST(Robot, TheLevelsAreDifferentAndHardCanBeBeaten) {
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        const int easy = pointsOfTheComputer(Level::Easy, seed);
        const int normal = pointsOfTheComputer(Level::Normal, seed);
        const int hard = pointsOfTheComputer(Level::Hard, seed);
        RecordProperty("seed" + std::to_string(seed),
                       std::to_string(easy) + " " + std::to_string(normal) + " " + std::to_string(hard));
        EXPECT_LT(easy, normal);
        EXPECT_LT(normal, hard);
        EXPECT_LT(hard, 190) << "95 % of 200";
        EXPECT_GT(normal, 5);
    }
}

TEST(Robot, ItMovesLikeAPlayer) {
    for (const Level level : kLevels) {
        const double most = Robot::skillOf(level).speed / 240 + 1e-9;
        EXPECT_LE(Robot::skillOf(level).speed, kPlayerSpeed);
        Match match(1000, 5);
        Robot robot(level, 6);
        double last = match.paddle(Side::Left);
        double lastMove = 0;
        int turns = 0;
        int contacts = 0;
        for (int step = 0; step < 240 * 300; ++step) {
            if (match.phase() == Match::Phase::Waiting) {
                match.serve();
            }
            const Match::Events events = match.step(robot.decide(&match.ball()), PaddleOrder::jumpTo(match.ball().y + 20));
            contacts += events.paddle;
            const double move = match.paddle(Side::Left) - last;
            last += move;
            ASSERT_LE(std::abs(move), most);
            ASSERT_GE(last, kPaddleTop);
            ASSERT_LE(last, kPaddleBottom);
            turns += move * lastMove < 0;
            lastMove = move;
        }
        EXPECT_GT(contacts, 50);
        // Without trembling there is at most one change of the direction for each flight of the ball.
        EXPECT_LE(turns, 2 * contacts);
        RecordProperty("turns", turns);
        EXPECT_GT(turns, 0);
    }
}

TEST(Robot, ItNeedsTimeToReact) {
    for (const Level level : kLevels) {
        Robot robot(level, 1);
        const long delay = static_cast<long>(Robot::skillOf(level).delay * kStepsPerSecond);
        for (int step = 0; step < 500; ++step) {
            EXPECT_DOUBLE_EQ(robot.decide(nullptr).target, kMiddle);
        }
        Ball ball;
        ball.y = 60;
        ball.vx = -400;
        long steps = 0;
        while (robot.decide(&ball).target == kMiddle) {
            ++steps;
            ASSERT_LT(steps, 240);
        }
        EXPECT_EQ(steps, delay);
        EXPECT_GE(delay, 24) << "a tenth of a second";
    }
}

TEST(Robot, ItGuessesOnceForEachFlight) {
    Robot robot(Level::Hard, 1);
    Ball ball;
    ball.y = 100;
    ball.vx = -300;
    for (int i = 0; i < 100; ++i) {
        robot.decide(&ball);
    }
    const double target = robot.decide(&ball).target;
    EXPECT_NEAR(target, 100, Robot::skillOf(Level::Hard).error);
    for (int i = 0; i < 100; ++i) {
        EXPECT_DOUBLE_EQ(robot.decide(&ball).target, target);
    }
}

TEST(Robot, TheSameSeedPlaysTheSameWay) {
    EXPECT_EQ(pointsOfTheComputer(Level::Hard, 8), pointsOfTheComputer(Level::Hard, 8));
}
