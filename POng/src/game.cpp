#include "game.h"

#include <algorithm>
#include <cmath>

namespace pong {
namespace {

constexpr double kDeadZone = 0.15;

// The computer player must not know the coming serves, so it has random numbers of its own.
constexpr std::uint64_t kRobotSeed = 0x9e3779b97f4a7c15;

} // namespace

double stickSpeed(double axis) {
    const double size = std::min(std::abs(axis), 1.0);
    if (!(size > kDeadZone)) {
        return 0;
    }
    return std::copysign((size - kDeadZone) / (1 - kDeadZone), axis);
}

Game::Game(const GameSettings& settings)
    : settings_(settings), match_(settings.points, settings.seed), robot_(settings.level, settings.seed ^ kRobotSeed),
      control_(settings.control), hasSound_(settings.sound), isFullScreen_(settings.fullScreen) {}

Game::Screen Game::screen() const {
    if (!hasStarted_) {
        return Screen::Title;
    }
    if (isPaused_) {
        return Screen::Paused;
    }
    switch (match_.phase()) {
    case Match::Phase::Waiting:
        return Screen::Waiting;
    case Match::Phase::Rally:
        return Screen::Rally;
    case Match::Phase::Over:
        break;
    }
    return Screen::Over;
}

bool Game::isMoving() const {
    return screen() == Screen::Waiting || screen() == Screen::Rally;
}

void Game::press(Key key) {
    if (!held_.insert(key).second) {
        return;
    }
    switch (key) {
    case Key::Go:
        go();
        break;
    case Key::Pause:
        if (isPaused_) {
            go();
        } else {
            isPaused_ = isMoving();
        }
        break;
    case Key::Sound:
        hasSound_ = !hasSound_;
        break;
    case Key::FullScreen:
        isFullScreen_ = !isFullScreen_;
        break;
    case Key::Quit:
        wantsToQuit_ = true;
        break;
    case Key::LeftUp:
    case Key::LeftDown:
    case Key::RightUp:
    case Key::RightDown:
        break; // these act as long as they are held
    }
}

void Game::release(Key key) {
    held_.erase(key);
}

void Game::pressButton() {
    go();
}

void Game::go() {
    if (isControllerLost_) {
        useMouse();
    }
    switch (screen()) {
    case Screen::Title:
        hasStarted_ = true;
        break;
    case Screen::Waiting:
        match_.serve();
        break;
    case Screen::Rally:
        break;
    case Screen::Paused:
        isPaused_ = false;
        break;
    case Screen::Over:
        match_.restart();
        // The new game begins like the first one: the paddles stay in the middle until somebody moves them.
        leftPlace_.reset();
        rightPlace_.reset();
        break;
    }
}

void Game::useMouse() {
    control_ = Control::Mouse;
    isControllerLost_ = false;
    rightPlace_.reset();
}

void Game::pointAt(double y) {
    if (control_ == Control::Mouse) {
        rightPlace_ = y;
    }
}

void Game::moveStick(double axis, int cross) {
    stick_ = cross != 0 ? std::clamp(cross, -1, 1) : stickSpeed(axis);
}

void Game::controllerLost() {
    stick_ = 0;
    if (control_ != Control::Joystick) {
        return;
    }
    isControllerLost_ = true;
    isPaused_ = isPaused_ || isMoving();
}

void Game::controllerBack() {
    if (settings_.control == Control::Joystick) {
        control_ = Control::Joystick;
        isControllerLost_ = false;
        rightPlace_.reset();
    }
}

void Game::focusLost() {
    isPaused_ = isPaused_ || isMoving();
}

void Game::place(Side side, double y) {
    (side == Side::Left ? leftPlace_ : rightPlace_) = y;
}

double Game::keys(Key up, Key down) const {
    return kPlayerSpeed * (static_cast<int>(held_.count(down)) - static_cast<int>(held_.count(up)));
}

PaddleOrder Game::orderFor(Side side) {
    const std::optional<double>& place = side == Side::Left ? leftPlace_ : rightPlace_;
    if (place) {
        return PaddleOrder::jumpTo(*place);
    }
    if (side == Side::Left) {
        if (settings_.twoPlayers) {
            return PaddleOrder::drive(keys(Key::LeftUp, Key::LeftDown));
        }
        return robot_.decide(match_.phase() == Match::Phase::Rally ? &match_.ball() : nullptr);
    }
    switch (control_) {
    case Control::Keyboard:
        return PaddleOrder::drive(keys(Key::RightUp, Key::RightDown));
    case Control::Joystick:
        return PaddleOrder::drive(kPlayerSpeed * stick_);
    case Control::Mouse:
        break;
    }
    return PaddleOrder::stay();
}

Match::Events Game::step() {
    if (!isMoving()) {
        return {};
    }
    ++steps_;
    const PaddleOrder left = orderFor(Side::Left);
    const PaddleOrder right = orderFor(Side::Right);
    return match_.step(left, right);
}

} // namespace pong
