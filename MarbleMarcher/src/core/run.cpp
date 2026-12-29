#include "core/run.hpp"

namespace marble {

Run::Run(const Level& level) : level_(level), goal_(level.goal()), solid_(level.shape.at(0)) {
    marble_.at = level.start;
    marble_.north = level.startNorth();
    before_ = marble_;
    landscapeBefore_ = solid_.landscape();
}

World Run::world() const {
    World world;
    world.surface = &solid_;
    world.radius = level_.radius;
    world.planet = level_.planet;
    world.goal = goalCounts_ ? &goal_ : nullptr;
    world.feel = feel_;
    world.touchGrain = touchGrain_;
    return world;
}

vec3 Run::up() const { return upAt(world(), marble_.at); }

StepReport Run::step(const Steering& steering) {
    if (state_ != State::rolling) {
        return {};
    }
    before_ = marble_;
    landscapeBefore_ = solid_.landscape();
    ++steps_;
    if (level_.shape.moves() && !frozen_) {
        ++motion_;
        solid_ = Solid(solid_.landscape(), level_.shape.at(static_cast<real>(motion_)));
    } else if (solid_.moves()) {
        solid_ = Solid(solid_.landscape());
    }
    const StepReport report = moveMarble(marble_, world(), steering);
    rolled_.roll(marble_.at - before_.at, up(), level_.radius);
    if (report.goal) {
        state_ = State::goal;
    } else if (report.crushed) {
        state_ = State::crushed;
    } else if (level_.lost(marble_.at)) {
        state_ = State::fallen;
    }
    return report;
}

void Run::jumpTo(const Marble& marble, std::int64_t steps) {
    marble_ = before_ = marble;
    steps_ = motion_ = steps;
    state_ = State::rolling;
    if (level_.shape.moves()) {
        solid_ = Solid(level_.shape.at(static_cast<real>(motion_)));
        landscapeBefore_ = solid_.landscape();
    }
}

void Run::change(const Level& level, const Feel& feel, bool goalCounts, bool frozen) {
    level_ = level;
    goal_ = level.goal();
    feel_ = feel;
    goalCounts_ = goalCounts;
    frozen_ = frozen;
    solid_ = Solid(level_.shape.at(static_cast<real>(motion_)));
    landscapeBefore_ = solid_.landscape();
}

}  // namespace marble
