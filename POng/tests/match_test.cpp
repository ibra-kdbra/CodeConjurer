#include "clock.h"
#include "game.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace pong;

namespace {

// Paddles that are never where the ball arrives.
PaddleOrder awayFrom(const Ball& ball, double line) {
    return PaddleOrder::jumpTo(heightAt(ball, line) > kMiddle ? kPaddleTop : kPaddleBottom);
}

// A rally that `winner` wins. The other side does not touch the ball.
void letWin(Match& match, Side winner) {
    match.serve();
    ASSERT_EQ(match.phase(), Match::Phase::Rally);
    while (match.phase() == Match::Phase::Rally) {
        const Ball& ball = match.ball();
        const PaddleOrder left = winner == Side::Left ? PaddleOrder::jumpTo(ball.y) : awayFrom(ball, kLeftLine);
        const PaddleOrder right = winner == Side::Right ? PaddleOrder::jumpTo(ball.y) : awayFrom(ball, kRightLine);
        match.step(left, right);
    }
}

const PaddleOrder kStay = PaddleOrder::stay();

} // namespace

TEST(Match, TheServe) {
    int toLeft = 0;
    double steepest = 0;
    for (std::uint64_t seed = 0; seed < 500; ++seed) {
        Match match(5, seed);
        EXPECT_EQ(match.phase(), Match::Phase::Waiting);
        for (int i = 0; i < 100; ++i) {
            match.step(kStay, kStay);
        }
        EXPECT_DOUBLE_EQ(match.ball().x, 320) << "the ball waits";
        match.serve();
        const Ball& ball = match.ball();
        EXPECT_DOUBLE_EQ(ball.x, 320);
        EXPECT_DOUBLE_EQ(ball.y, 240);
        EXPECT_NEAR(ball.speed(), 400, 1e-9);
        const double angle = std::atan2(std::abs(ball.vy), std::abs(ball.vx)) * 180 / 3.14159265358979323846;
        EXPECT_LE(angle, 45 + 1e-9);
        steepest = std::max(steepest, angle);
        toLeft += ball.vx < 0;
    }
    EXPECT_GT(steepest, 43);
    EXPECT_GT(toLeft, 200) << "both sides are equally likely";
    EXPECT_LT(toLeft, 300);
}

TEST(Match, PointsAndTheNextServe) {
    Match match(5, 1);
    int left = 0;
    int right = 0;
    for (const Side winner : {Side::Left, Side::Right, Side::Right, Side::Left, Side::Left}) {
        letWin(match, winner);
        (winner == Side::Left ? left : right) += 1;
        EXPECT_EQ(match.score(Side::Left), left);
        EXPECT_EQ(match.score(Side::Right), right);
        EXPECT_EQ(match.phase(), Match::Phase::Waiting);
        EXPECT_DOUBLE_EQ(match.ball().x, 320);
        Match copy = match;
        copy.serve();
        EXPECT_EQ(copy.ball().vx > 0, winner == Side::Left) << "the serve goes to the side that lost the point";
        EXPECT_NEAR(copy.ball().speed(), 400, 1e-9) << "a new ball is slow again";
    }
}

TEST(Match, APointIsGivenWhenTheBallHasLeftTheField) {
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        Match match(5, seed);
        match.serve();
        double lastX = 320;
        while (!match.step(awayFrom(match.ball(), kLeftLine), awayFrom(match.ball(), kRightLine)).point) {
            lastX = match.ball().x;
            ASSERT_GT(lastX, -5);
            ASSERT_LT(lastX, 645);
        }
        // One step earlier the ball was still there, and it cannot move farther than this in one step.
        EXPECT_LT(std::min(lastX + 5, 645 - lastX), 400.0 / 240 + 1e-9);
        EXPECT_EQ(match.score(lastX < 320 ? Side::Right : Side::Left), 1);
        EXPECT_EQ(match.score(Side::Left) + match.score(Side::Right), 1);
    }
}

TEST(Match, TheEndAndANewGame) {
    for (const int points : {1, 5, 99}) {
        Match match(points, 9);
        for (int i = 0; i < points - 1; ++i) {
            letWin(match, Side::Left);
            letWin(match, Side::Right);
        }
        EXPECT_EQ(match.phase(), Match::Phase::Waiting);
        match.restart();
        EXPECT_EQ(match.score(Side::Left), points - 1) << "only possible at the end";
        letWin(match, Side::Right);
        EXPECT_EQ(match.phase(), Match::Phase::Over);
        EXPECT_EQ(match.leader(), Side::Right);

        const double paddle = match.paddle(Side::Left);
        match.serve();
        for (int i = 0; i < 1000; ++i) {
            const Match::Events events = match.step(PaddleOrder::jumpTo(100), PaddleOrder::jumpTo(100));
            ASSERT_FALSE(events.point || events.paddle || events.wall);
        }
        EXPECT_EQ(match.phase(), Match::Phase::Over);
        EXPECT_EQ(match.score(Side::Right), points);
        EXPECT_EQ(match.score(Side::Left), points - 1);
        EXPECT_DOUBLE_EQ(match.paddle(Side::Left), paddle);

        match.restart();
        EXPECT_EQ(match.phase(), Match::Phase::Waiting);
        EXPECT_EQ(match.score(Side::Left) + match.score(Side::Right), 0);
        EXPECT_DOUBLE_EQ(match.paddle(Side::Left), 240);
        match.serve();
        EXPECT_LT(match.ball().vx, 0) << "the first serve goes to the side that lost the last point";
    }
}

TEST(Match, PaddlesStayInsideTheField) {
    Match match(5, 1);
    match.step(PaddleOrder::jumpTo(-1000), PaddleOrder::jumpTo(1000));
    EXPECT_DOUBLE_EQ(match.paddle(Side::Left), 30);
    EXPECT_DOUBLE_EQ(match.paddle(Side::Right), 450);
    for (int i = 0; i < 480; ++i) {
        match.step(PaddleOrder::drive(500), PaddleOrder::drive(-500));
    }
    EXPECT_DOUBLE_EQ(match.paddle(Side::Left), 450);
    EXPECT_DOUBLE_EQ(match.paddle(Side::Right), 30);
    match.step(PaddleOrder::drive(-500), kStay);
    EXPECT_NEAR(match.paddle(Side::Left), 450 - 500.0 / 240, 1e-9);
    EXPECT_DOUBLE_EQ(match.paddle(Side::Right), 30);
}

TEST(Match, OneContactIsOneEvent) {
    // A rally between two paddles that always follow the ball.
    Match match(5, 4);
    match.serve();
    double speed = 400;
    int hits = 0;
    for (int step = 0; step < 240 * 60; ++step) {
        const PaddleOrder follow = PaddleOrder::jumpTo(match.ball().y + 10);
        const bool isHit = match.step(follow, follow).paddle;
        if (isHit) {
            ++hits;
            speed = std::min(speed * 1.04, 1000.0);
        }
        ASSERT_NEAR(match.ball().speed(), speed, 1e-6);
    }
    EXPECT_GT(hits, 40);
}

TEST(Clock, WholeStepsWithoutLosingTheRest) {
    StepClock clock;
    EXPECT_EQ(clock.stepsFor(0.004), 0);
    EXPECT_EQ(clock.stepsFor(0.004), 1);
    EXPECT_EQ(clock.stepsFor(1), 240);
    EXPECT_EQ(clock.stepsFor(0), 0);
}

TEST(Clock, TheDisplayHasNoInfluenceOnTheGame) {
    const auto play = [](const std::vector<double>& pieces) {
        GameSettings settings;
        settings.seed = 11;
        settings.level = Level::Hard;
        Game game(settings);
        game.pressButton();
        game.pressButton();
        StepClock clock;
        double time = 0;
        long steps = 0;
        for (std::size_t i = 0; time < 10 - 1e-9; ++i) {
            const double piece = std::min(pieces[i % pieces.size()], 10 - time);
            time += piece;
            for (long due = clock.stepsFor(piece); due > 0; --due, ++steps) {
                game.step();
                if (game.screen() == Game::Screen::Waiting) {
                    game.pressButton();
                }
            }
        }
        EXPECT_EQ(steps, 2400);
        return game;
    };
    const Game reference = play({10});
    for (const std::vector<double>& pieces :
         {std::vector<double>{1.0 / 30}, {1.0 / 60}, {1.0 / 144}, {1.0 / 1000}, {0.0031, 0.05, 0.0001, 0.0177, 0.09}}) {
        const Game game = play(pieces);
        EXPECT_DOUBLE_EQ(game.match().ball().x, reference.match().ball().x);
        EXPECT_DOUBLE_EQ(game.match().ball().y, reference.match().ball().y);
        EXPECT_DOUBLE_EQ(game.match().ball().vy, reference.match().ball().vy);
        EXPECT_DOUBLE_EQ(game.match().paddle(Side::Left), reference.match().paddle(Side::Left));
        EXPECT_EQ(game.match().score(Side::Left), reference.match().score(Side::Left));
    }
}
