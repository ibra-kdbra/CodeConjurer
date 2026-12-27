#include "ball.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace pong {
namespace {

constexpr double kNever = std::numeric_limits<double>::infinity();
constexpr double kRadians = 3.14159265358979323846 / 180;

// Positions are sums of many small steps. A ball that touches the very end of a paddle must not miss it because of
// the last digit.
constexpr double kRounding = 1e-6;

double timeTo(double from, double to, double velocity) {
    return std::max(0.0, (to - from) / velocity);
}

} // namespace

double Ball::speed() const {
    return std::hypot(vx, vy);
}

void bounceOff(Ball& ball, Side paddle, double offset) {
    const double speed = std::min(ball.speed() * kSpeedUp, kGreatestSpeed);
    const double angle = kHitAngle * kRadians * std::clamp(offset / kReach, -1.0, 1.0);
    ball.vx = speed * std::cos(angle) * (paddle == Side::Left ? 1 : -1);
    ball.vy = speed * std::sin(angle);
}

FlightEvents fly(Ball& ball, const PaddleWay& left, const PaddleWay& right, double seconds) {
    FlightEvents events;
    double now = 0;
    while (now < seconds) {
        const bool toLeft = ball.vx < 0;
        const double line = toLeft ? kLeftLine : kRightLine;
        const double edge = toLeft ? -kBallSize / 2 : kFieldWidth + kBallSize / 2;
        const bool canHit = !ball.missed && ball.vx != 0 && (toLeft ? ball.x >= line : ball.x <= line);

        const double untilWall = ball.vy < 0   ? timeTo(ball.y, kBallTop, ball.vy)
                                 : ball.vy > 0 ? timeTo(ball.y, kBallBottom, ball.vy)
                                               : kNever;
        const double untilLine = canHit ? timeTo(ball.x, line, ball.vx) : kNever;
        const double untilEdge = ball.vx != 0 ? timeTo(ball.x, edge, ball.vx) : kNever;
        const double rest = seconds - now;
        const double next = std::min({untilWall, untilLine, untilEdge, rest});

        ball.x += ball.vx * next;
        ball.y += ball.vy * next;
        now += next;
        if (next == untilWall) {
            ball.y = ball.vy < 0 ? kBallTop : kBallBottom;
            ball.vy = -ball.vy;
            ++events.walls;
        } else if (next == untilLine) {
            ball.x = line;
            const PaddleWay& way = toLeft ? left : right;
            const double offset = ball.y - (way.from + (way.to - way.from) * (now / seconds));
            if (std::abs(offset) <= kReach + kRounding) {
                bounceOff(ball, toLeft ? Side::Left : Side::Right, offset);
                ++events.hits;
            } else {
                ball.missed = true;
            }
        } else if (next == untilEdge) {
            events.out = toLeft ? Side::Left : Side::Right;
            break;
        } else {
            break;
        }
    }
    return events;
}

double heightAt(const Ball& ball, double x) {
    if (ball.vx == 0) {
        return ball.y;
    }
    // Reflections fold an endless straight line into the field, like a sheet of paper.
    constexpr double kWay = kBallBottom - kBallTop;
    const double straight = ball.y - kBallTop + ball.vy * (x - ball.x) / ball.vx;
    const double folded = std::fmod(std::fmod(straight, 2 * kWay) + 2 * kWay, 2 * kWay);
    return kBallTop + (folded <= kWay ? folded : 2 * kWay - folded);
}

} // namespace pong
