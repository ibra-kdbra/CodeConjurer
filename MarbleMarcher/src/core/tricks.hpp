// The functions that change the rules once all levels are finished. Runs with tricks are never saved.
#pragma once

#include <array>

#include "core/controls.hpp"
#include "core/level.hpp"

namespace marble {

enum class Trick { colours, fly, gravity, fast, noGoal, freeze, planet, size, numbers };
inline constexpr std::size_t trickCount = 9;

struct TrickInfo {
    Trick trick;
    int key;            // place on the keyboard
    const char* name;
};
// The list on the screen and the keys of the program are both made from this table.
const std::array<TrickInfo, trickCount>& tricks();

class Tricks {
public:
    // Switches a trick to its next state.
    void next(Trick trick);
    // A number of the landscape that the wheel changes: 0 to 8. Only while `numbers` is on.
    void chooseNumber(int index);
    int chosenNumber() const { return number_; }
    void turnWheel(int clicks);
    void reset() { *this = Tricks(); }

    bool any() const;
    bool on(Trick trick) const { return states_[static_cast<std::size_t>(trick)] != 0; }
    std::string stateText(Trick trick) const;
    static const char* numberName(int index);

    Level apply(const Level& level) const;
    Feel feel() const;

private:
    std::array<int, trickCount> states_{};
    std::array<int, 9> changes_{};
    int number_ = 0;
};

}  // namespace marble
