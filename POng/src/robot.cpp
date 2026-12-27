#include "robot.h"

namespace pong {

Robot::Skill Robot::skillOf(Level level) {
    switch (level) {
    case Level::Easy:
        return {190, 0.30, 44};
    case Level::Normal:
        return {270, 0.22, 38};
    case Level::Hard:
        return {360, 0.14, 32};
    }
    return {};
}

Robot::Robot(Level level, std::uint64_t seed)
    : skill_(skillOf(level)), chance_(seed), sights_(static_cast<std::size_t>(skill_.delay * kStepsPerSecond) + 1) {}

PaddleOrder Robot::decide(const Ball* ball) {
    sights_.pop_front();
    sights_.push_back(ball != nullptr ? Sight{true, *ball} : Sight{});
    const Sight& seen = sights_.front();

    const bool isComing = seen.inPlay && seen.ball.vx < 0 && seen.ball.x > kLeftLine;
    if (isComing && !isComing_) {
        // One guess for each flight. A new one in every step would make the paddle tremble.
        target_ = heightAt(seen.ball, kLeftLine) + chance_.between(-skill_.error, skill_.error);
    }
    isComing_ = isComing;
    if (!isComing) {
        return {kMiddle, skill_.speed / 2};
    }
    return {target_, skill_.speed};
}

} // namespace pong
