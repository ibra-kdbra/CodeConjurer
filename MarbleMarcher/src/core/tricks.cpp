#include "core/tricks.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace marble {
namespace {

// The states of the tricks that have more than "off" and "on".
constexpr std::array<real, 4> gravities{1, 0.35, 2.5, 0};
constexpr std::array<real, 4> sizes{1, 0.5, 2, 3};

int stateCount(Trick trick) {
    switch (trick) {
        case Trick::colours: return 6;
        case Trick::gravity: return static_cast<int>(gravities.size());
        case Trick::size: return static_cast<int>(sizes.size());
        default: return 2;
    }
}

// Turns the colours round the grey axis by exchanging and mixing the parts.
vec3 shifted(const vec3& c, int state) {
    switch (state) {
        case 1: return {c.y, c.z, c.x};
        case 2: return {c.z, c.x, c.y};
        case 3: return {c.z, c.y, c.x};
        case 4: return vec3((c.x + c.y + c.z) / 3);
        case 5: return max(vec3(1.05) - c, 0.0);
        default: return c;
    }
}

}  // namespace

const std::array<TrickInfo, trickCount>& tricks() {
    static constexpr std::array<TrickInfo, trickCount> all = {{
        {Trick::colours, place::f1, "Colours"},
        {Trick::fly, place::f1 + 1, "Fly freely"},
        {Trick::gravity, place::f1 + 2, "Gravity"},
        {Trick::fast, place::f1 + 3, "Fast marble"},
        {Trick::noGoal, place::f1 + 4, "Ignore the flag"},
        {Trick::freeze, place::f1 + 5, "Stop the landscape"},
        {Trick::planet, place::f1 + 6, "Down is the centre"},
        {Trick::size, place::f1 + 7, "Size of the marble"},
        {Trick::numbers, place::f1 + 8, "Change numbers"},
    }};
    return all;
}

void Tricks::next(Trick trick) {
    int& state = states_[static_cast<std::size_t>(trick)];
    state = (state + 1) % stateCount(trick);
    if (trick == Trick::numbers && state == 0) {
        changes_ = {};
    }
}

void Tricks::chooseNumber(int index) {
    if (on(Trick::numbers) && index >= 0 && index < static_cast<int>(changes_.size())) {
        number_ = index;
    }
}

void Tricks::turnWheel(int clicks) {
    if (on(Trick::numbers)) {
        int& change = changes_[static_cast<std::size_t>(number_)];
        change = std::clamp(change + std::clamp(clicks, -20, 20), -200, 200);
    }
}

bool Tricks::any() const {
    return std::any_of(states_.begin(), states_.end(), [](int state) { return state != 0; });
}

const char* Tricks::numberName(int index) {
    static constexpr std::array<const char*, 9> names = {"scale", "turn x", "turn y", "turn z", "shift x",
                                                          "shift y", "shift z", "leaf", "rounding"};
    return names[static_cast<std::size_t>(std::clamp(index, 0, 8))];
}

std::string Tricks::stateText(Trick trick) const {
    const int state = states_[static_cast<std::size_t>(trick)];
    const auto times = [](real factor) {
        std::string text = std::to_string(static_cast<int>(std::lround(factor * 100)));
        return text + " %";
    };
    switch (trick) {
        case Trick::colours: return state == 0 ? "off" : std::to_string(state);
        case Trick::gravity: return times(gravities[static_cast<std::size_t>(state)]);
        case Trick::size: return times(sizes[static_cast<std::size_t>(state)]);
        case Trick::numbers:
            if (state == 0) return "off";
            return std::to_string(number_ + 1) + " " + numberName(number_) + " " +
                   std::to_string(changes_[static_cast<std::size_t>(number_)]);
        default: return state == 0 ? "off" : "on";
    }
}

Level Tricks::apply(const Level& level) const {
    Level changed = level;
    const int colours = states_[static_cast<std::size_t>(Trick::colours)];
    for (vec3 Look::* item : {&Look::zenith, &Look::horizon, &Look::stoneA, &Look::stoneB, &Look::stoneC, &Look::groundColour, &Look::glass}) {
        changed.look.*item = shifted(changed.look.*item, colours);
    }
    changed.radius *= sizes[static_cast<std::size_t>(states_[static_cast<std::size_t>(Trick::size)])];
    if (on(Trick::planet) && !level.planet) {
        changed.planet = true;
        changed.limit = 50;
    }
    Shape& shape = changed.shape;
    const auto by = [&](int index, real unit) { return changes_[static_cast<std::size_t>(index)] * unit; };
    shape.scale = clamp(shape.scale + by(0, 0.005), 1.05, 8);
    shape.turn += vec3(by(1, 0.5), by(2, 0.5), by(3, 0.5));
    shape.shift += vec3(by(4, 0.01), by(5, 0.01), by(6, 0.01));
    shape.leafHalf = max(shape.leafHalf + vec3(by(7, 0.01)), 0.0);
    shape.leafRound = max(shape.leafRound + by(8, 0.01), 0.0);
    return changed;
}

Feel Tricks::feel() const {
    Feel feel;
    feel.gravity *= gravities[static_cast<std::size_t>(states_[static_cast<std::size_t>(Trick::gravity)])];
    if (on(Trick::fast)) {
        feel.pushOnGround *= 2.5;
        feel.pushInAir *= 2.5;
    }
    return feel;
}

}  // namespace marble
