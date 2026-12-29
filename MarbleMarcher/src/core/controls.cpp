#include "core/controls.hpp"

#include <algorithm>
#include <cmath>

#include "core/turns.hpp"

namespace marble {

const std::array<ActionInfo, actionCount>& actions() {
    static constexpr std::array<ActionInfo, actionCount> all = {{
        {Action::ahead, "ahead", "Roll ahead", place::w, place::up},
        {Action::left, "left", "Roll left", place::a, place::left},
        {Action::back, "back", "Roll back", place::s, place::down},
        {Action::right, "right", "Roll right", place::d, place::right},
        {Action::restart, "restart", "Restart level", place::r, 0},
        {Action::pause, "pause", "Pause", place::escape, 0},
        {Action::closer, "closer", "Camera closer", place::pageUp, 0},
        {Action::farther, "farther", "Camera farther", place::pageDown, 0},
    }};
    return all;
}

Bindings::Bindings() {
    for (const ActionInfo& info : actions()) {
        set(info.action, info.first, info.second);
    }
}

void Bindings::set(Action action, int first, int second) { places_[index(action)] = {first, second}; }

void Bindings::bind(Action action, int place) {
    for (auto& slots : places_) {
        for (int& slot : slots) {
            if (slot == place) slot = 0;
        }
        if (slots[0] == 0) std::swap(slots[0], slots[1]);
    }
    places_[index(action)][0] = place;
}

bool Bindings::uses(Action action, int place) const {
    const auto& slots = places_[index(action)];
    return place != 0 && (slots[0] == place || slots[1] == place);
}

bool HeldKeys::holds(const Bindings& bindings, Action action) const {
    return held_.count(bindings.place(action, 0)) > 0 || held_.count(bindings.place(action, 1)) > 0;
}

std::uint8_t HeldKeys::steering(const Bindings& bindings) const {
    int keys = 0;
    if (holds(bindings, Action::ahead)) keys |= Steering::ahead;
    if (holds(bindings, Action::back)) keys |= Steering::back;
    if (holds(bindings, Action::left)) keys |= Steering::left;
    if (holds(bindings, Action::right)) keys |= Steering::right;
    return static_cast<std::uint8_t>(keys);
}

namespace {

constexpr double radiansPerPart = MouseTurn::radiansPerCount / 100.0;  // a part is a count at 1 %
constexpr double degreesPerPart = radiansPerPart * 180.0 / pi;

}  // namespace

void MouseTurn::start(std::uint16_t heading, double pitchDegrees) {
    first_ = heading;
    firstPitch_ = pitchDegrees;
    sum_ = 0;
    tilt_ = 0;
}

void MouseTurn::move(int right, int down, int percent, bool inverted) {
    sum_ += static_cast<std::int64_t>(right) * percent;
    // The mouse does not have to come back the way it has gone beyond the ends.
    const auto end = [&](double pitch) { return static_cast<std::int64_t>(std::lround((pitch - firstPitch_) / degreesPerPart)); };
    tilt_ = std::clamp(tilt_ + static_cast<std::int64_t>(inverted ? -down : down) * percent, end(lowestPitch) - 1, end(highestPitch) + 1);
}

double MouseTurn::pitch() const {
    return std::clamp(firstPitch_ + static_cast<double>(tilt_) * degreesPerPart, lowestPitch, highestPitch);
}

double MouseTurn::headingTurns() const {
    return first_ / 65536.0 + static_cast<double>(sum_) * (radiansPerPart / (2.0 * pi));
}

std::uint16_t MouseTurn::heading() const {
    return static_cast<std::uint16_t>(static_cast<std::int64_t>(std::floor(headingTurns() * 65536.0 + 0.5)) & 0xffff);
}

}  // namespace marble
