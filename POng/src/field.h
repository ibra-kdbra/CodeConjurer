// The playing field and the numbers of the rules. Lengths are in units of the field, y grows downwards.
#pragma once

namespace pong {

constexpr double kFieldWidth = 640;
constexpr double kFieldHeight = 480;

constexpr double kBallSize = 10;
constexpr double kPaddleWidth = 10;
constexpr double kPaddleHeight = 60;
constexpr double kPaddleFront = 50; // distance of the front side from the edge of the field

constexpr double kServeSpeed = 400; // units per second
constexpr double kGreatestSpeed = 1000;
constexpr double kSpeedUp = 1.04; // with every hit
constexpr double kServeAngle = 45; // degrees, up or down at most
constexpr double kHitAngle = 60;

constexpr double kPlayerSpeed = 500; // of a paddle that is moved with keys or a stick

// Centres of ball and paddles at the ends of their ways.
constexpr double kBallTop = kBallSize / 2;
constexpr double kBallBottom = kFieldHeight - kBallSize / 2;
constexpr double kPaddleTop = kPaddleHeight / 2;
constexpr double kPaddleBottom = kFieldHeight - kPaddleHeight / 2;
constexpr double kMiddle = kFieldHeight / 2;

// The ball touches a paddle when its centre reaches one of these lines, and when the centres of both are not farther
// apart than kReach.
constexpr double kLeftLine = kPaddleFront + kBallSize / 2;
constexpr double kRightLine = kFieldWidth - kPaddleFront - kBallSize / 2;
constexpr double kReach = (kPaddleHeight + kBallSize) / 2;

enum class Side { Left, Right };

constexpr Side opposite(Side side) {
    return side == Side::Left ? Side::Right : Side::Left;
}

} // namespace pong
