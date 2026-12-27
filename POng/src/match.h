// One game up to the winning point: serve, rally, points.
#pragma once

#include "ball.h"

#include <cstdint>
#include <random>

namespace pong {

// The rules advance in steps of this length, whatever the display does.
constexpr int kStepsPerSecond = 240;
constexpr double kStep = 1.0 / kStepsPerSecond;

// How a paddle moves during the next step: towards a place, not faster than allowed.
struct PaddleOrder {
    double target = kMiddle;
    double speed = 0; // units per second

    static PaddleOrder stay() { return {}; }
    static PaddleOrder jumpTo(double y); // for a pointer, which is wherever the hand puts it
    static PaddleOrder drive(double velocity); // negative is up
};

// Even random numbers from 0 to 1 that are the same with every compiler.
class Chance {
public:
    explicit Chance(std::uint64_t seed) : engine_(seed) {}
    double next();
    double between(double low, double high) { return low + (high - low) * next(); }

private:
    std::mt19937_64 engine_;
};

class Match {
public:
    enum class Phase { Waiting, Rally, Over };

    struct Events {
        bool paddle = false;
        bool wall = false;
        bool point = false;
    };

    Match(int pointsToWin, std::uint64_t seed);

    // Only possible while the ball waits in the middle.
    void serve();

    // Starts again with 0 : 0, only possible after the end.
    void restart();

    Events step(const PaddleOrder& left, const PaddleOrder& right);

    Phase phase() const { return phase_; }
    const Ball& ball() const { return ball_; }
    double paddle(Side side) const { return side == Side::Left ? left_ : right_; }
    int score(Side side) const { return side == Side::Left ? leftScore_ : rightScore_; }
    Side leader() const { return leftScore_ > rightScore_ ? Side::Left : Side::Right; }

private:
    void give(Side winner);

    int pointsToWin_;
    Chance chance_;
    Phase phase_ = Phase::Waiting;
    Ball ball_;
    double left_ = kMiddle;
    double right_ = kMiddle;
    int leftScore_ = 0;
    int rightScore_ = 0;
    Side serveTo_;
};

} // namespace pong
