// Keys and mouse. Keys are places on the keyboard (USB usage numbers, the same as SDL's scancodes), not letters.
#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <string_view>

#include "core/marble.hpp"

namespace marble {

namespace place {
inline constexpr int a = 4, d = 7, e = 8, m = 16, q = 20, r = 21, s = 22, w = 26, one = 30, nine = 38, enter = 40,
                     escape = 41, backspace = 42, tab = 43, space = 44, f1 = 58, f12 = 69, pageUp = 75, pageDown = 78,
                     right = 79, left = 80, down = 81, up = 82, keypadEnter = 88;
inline constexpr int last = 511;
}  // namespace place

enum class Action { ahead, left, back, right, restart, pause, closer, farther };
inline constexpr std::size_t actionCount = 8;

struct ActionInfo {
    Action action;
    const char* key;    // name in the settings file
    const char* label;  // name on the screen
    int first;
    int second;         // 0: none
};
const std::array<ActionInfo, actionCount>& actions();

class Bindings {
public:
    Bindings();
    int place(Action action, int slot) const { return places_[index(action)][static_cast<std::size_t>(slot)]; }
    // The first place of an action. A place that is used elsewhere is taken away there.
    void bind(Action action, int place);
    void set(Action action, int first, int second);
    bool uses(Action action, int place) const;
    bool operator==(const Bindings&) const = default;

private:
    static std::size_t index(Action action) { return static_cast<std::size_t>(action); }
    std::array<std::array<int, 2>, actionCount> places_{};
};

class HeldKeys {
public:
    void press(int place) { held_.insert(place); }
    void release(int place) { held_.erase(place); }
    void releaseAll() { held_.clear(); }
    bool any() const { return !held_.empty(); }
    bool holds(const Bindings& bindings, Action action) const;
    std::uint8_t steering(const Bindings& bindings) const;  // bits of Steering::Key

private:
    std::set<int> held_;
};

// The direction of view. Adds up whole counts of the mouse, so the angle depends only on the way of the mouse, not on
// how it was cut into events or how long a picture took.
class MouseTurn {
public:
    static constexpr double radiansPerCount = 0.005;  // at 100 %
    static constexpr double lowestPitch = -35, highestPitch = 85;

    void start(std::uint16_t heading, double pitchDegrees = 24);
    void move(int right, int down, int percent, bool inverted);
    std::uint16_t heading() const;
    double headingTurns() const;
    double pitch() const;

private:
    std::uint16_t first_ = 0;
    double firstPitch_ = 24;
    std::int64_t sum_ = 0;     // counts times percent, to the right
    std::int64_t tilt_ = 0;    // the same downwards
};

}  // namespace marble
