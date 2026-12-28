#include "kfs/vehicle.hpp"

#include <cmath>

#include "arc.hpp"
#include "kfs/angle.hpp"

namespace kfs {

VehicleState moved(const VehicleState& state, double wheelbase, double acceleration, double seconds) {
    const double way = (state.speed + 0.5 * acceleration * seconds) * seconds;  // negative in reverse
    const double turn = way * std::tan(state.steering) / wheelbase;
    // The straight line between both ends of the arc points in the direction of the mean heading.
    const double chord = way * sinc(0.5 * turn);
    const double direction = state.heading + 0.5 * turn;
    VehicleState next = state;
    next.x += chord * std::cos(direction);
    next.y += chord * std::sin(direction);
    next.heading = wrap_angle(state.heading + turn);
    next.speed += acceleration * seconds;
    next.turned += turn;
    return next;
}

}  // namespace kfs
