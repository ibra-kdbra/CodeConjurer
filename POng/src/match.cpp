#include "match.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace pong {
namespace {

double moved(double from, const PaddleOrder& order) {
    const double target = std::clamp(order.target, kPaddleTop, kPaddleBottom);
    const double most = order.speed * kStep;
    return std::abs(target - from) <= most ? target : from + (target > from ? most : -most);
}

} // namespace

PaddleOrder PaddleOrder::jumpTo(double y) {
    return {y, std::numeric_limits<double>::infinity()};
}

PaddleOrder PaddleOrder::drive(double velocity) {
    return {velocity < 0 ? kPaddleTop : kPaddleBottom, std::abs(velocity)};
}

double Chance::next() {
    // The standard fixes the numbers of the engine, but not the results of its distributions.
    return static_cast<double>(engine_() >> 11) / static_cast<double>(std::uint64_t{1} << 53);
}

Match::Match(int pointsToWin, std::uint64_t seed)
    : pointsToWin_(pointsToWin), chance_(seed), serveTo_(chance_.next() < 0.5 ? Side::Left : Side::Right) {}

void Match::serve() {
    if (phase_ != Phase::Waiting) {
        return;
    }
    constexpr double kRadians = 3.14159265358979323846 / 180;
    const double angle = chance_.between(-kServeAngle, kServeAngle) * kRadians;
    ball_ = Ball{};
    ball_.vx = kServeSpeed * std::cos(angle) * (serveTo_ == Side::Left ? -1 : 1);
    ball_.vy = kServeSpeed * std::sin(angle);
    phase_ = Phase::Rally;
}

void Match::restart() {
    if (phase_ != Phase::Over) {
        return;
    }
    leftScore_ = 0;
    rightScore_ = 0;
    left_ = kMiddle;
    right_ = kMiddle;
    phase_ = Phase::Waiting;
}

void Match::give(Side winner) {
    int& score = winner == Side::Left ? leftScore_ : rightScore_;
    ++score;
    serveTo_ = opposite(winner);
    ball_ = Ball{};
    phase_ = score >= pointsToWin_ ? Phase::Over : Phase::Waiting;
}

Match::Events Match::step(const PaddleOrder& left, const PaddleOrder& right) {
    Events events;
    if (phase_ == Phase::Over) {
        return events;
    }
    const PaddleWay leftWay{left_, moved(left_, left)};
    const PaddleWay rightWay{right_, moved(right_, right)};
    left_ = leftWay.to;
    right_ = rightWay.to;
    if (phase_ == Phase::Rally) {
        const FlightEvents flight = fly(ball_, leftWay, rightWay, kStep);
        events.paddle = flight.hits > 0;
        events.wall = flight.walls > 0;
        if (flight.out) {
            events.point = true;
            give(opposite(*flight.out));
        }
    }
    return events;
}

} // namespace pong
