// One try at a level, from GO to the flag or to the bottom.
#pragma once

#include <cstdint>
#include <memory>

#include "core/level.hpp"
#include "core/rolled.hpp"

namespace marble {

inline constexpr std::int64_t longestRun = 100 * 60 * stepsPerSecond;  // what the clock can show, in steps

class Run {
public:
    enum class State { rolling, goal, fallen, crushed };

    explicit Run(const Level& level);

    // Calculates one step. Does nothing any more once the run is over.
    StepReport step(const Steering& steering);

    State state() const { return state_; }
    std::int64_t steps() const { return steps_; }
    std::int64_t motion() const { return motion_; }   // steps the landscape has moved
    const Marble& marble() const { return marble_; }
    const Marble& before() const { return before_; }  // one step earlier, for pictures between two steps
    const Solid& solid() const { return solid_; }
    const Landscape& landscape() const { return solid_.landscape(); }
    const Landscape& landscapeBefore() const { return landscapeBefore_; }
    const Level& level() const { return level_; }
    vec3 up() const;
    const Rolled& rolled() const { return rolled_; }  // for pictures

    // Continues from another moment of the same level.
    void jumpTo(const Marble& marble, std::int64_t steps);

    // For the trick functions: other rules from the next step on. The marble stays where it is.
    void change(const Level& level, const Feel& feel, bool goalCounts, bool frozen);
    // Faster but less exact contacts, for estimates.
    void setTouchGrain(real grain) { touchGrain_ = grain; }
    void place(const Marble& marble) { marble_ = before_ = marble; }

private:
    World world() const;

    Level level_;
    Goal goal_;
    Feel feel_;
    bool goalCounts_ = true;
    bool frozen_ = false;
    real touchGrain_ = World{}.touchGrain;
    std::int64_t motion_ = 0;  // step number the landscape is at
    std::int64_t steps_ = 0;
    State state_ = State::rolling;
    Marble marble_;
    Marble before_;
    Rolled rolled_;
    Landscape landscapeBefore_;
    Solid solid_;
};

}  // namespace marble
