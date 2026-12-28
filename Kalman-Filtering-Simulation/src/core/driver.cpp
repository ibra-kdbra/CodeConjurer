#include "driver.hpp"

#include <algorithm>
#include <cmath>

namespace kfs {

Driver::Driver(const Scenario& scenario) : limits_(scenario.vehicle), course_(scenario.course) {}

bool Driver::done(const Order& order, const VehicleState& state) const {
    switch (order.kind) {
        case Order::Kind::go_to: return std::hypot(order.x - state.x, order.y - state.y) < arrival_radius;
        case Order::Kind::turn:
            return std::abs(wrap_angle(to_radians(order.heading_deg) - state.heading)) < heading_tolerance;
        case Order::Kind::hold:
        case Order::Kind::stop: return waited_ >= order.seconds - 1e-9;
    }
    return true;
}

double Driver::steer(VehicleState& state, double seconds) {
    given_up_.reset();
    for (; current_ < course_.size(); ++current_, fresh_ = true) {
        if (fresh_) {
            fresh_ = false;
            turned_before_ = state.turned;
            waited_ = 0.0;
        }
        if (done(course_[current_], state)) continue;
        if (std::abs(state.turned - turned_before_) <= give_up_turn) break;
        given_up_ = current_;
    }

    double wanted_speed = 0.0;
    double wanted_steering = 0.0;
    if (current_ < course_.size()) {
        const Order& order = course_[current_];
        wanted_speed = order.speed;
        double bend = 0.0;  // wanted change of heading per metre of way, positive to the left
        if (order.kind == Order::Kind::go_to) {
            const double dx = order.x - state.x;
            const double dy = order.y - state.y;
            const double travel = order.speed < 0 ? state.heading + pi : state.heading;
            const double aside = wrap_angle(std::atan2(dy, dx) - travel);
            // The circle that starts in the direction of travel and leads through the point. If the point lies behind,
            // turn as sharply as possible.
            bend = std::abs(aside) > pi / 2 ? std::copysign(1e3, aside) : 2.0 * std::sin(aside) / std::hypot(dx, dy);
        } else if (order.kind == Order::Kind::turn) {
            const double missing = wrap_angle(to_radians(order.heading_deg) - state.heading);
            bend = missing / (0.6 * std::max(std::abs(state.speed), 0.5));  // take 0.6 s for what is missing
        }
        // In reverse the same steering angle turns the vehicle the other way round.
        wanted_steering = std::atan(limits_.wheelbase_m * (order.speed < 0 ? -bend : bend));
        if (order.kind != Order::Kind::stop || std::abs(state.speed) < 1e-9) waited_ += seconds;
    }
    const double most_steering = to_radians(limits_.max_steer_deg);
    const double most_change = to_radians(limits_.steer_rate_deg_s) * seconds;
    wanted_steering = std::clamp(wanted_steering, -most_steering, most_steering);
    state.steering += std::clamp(wanted_steering - state.steering, -most_change, most_change);

    const double acceleration = (wanted_speed - state.speed) / seconds;
    return std::clamp(acceleration, -limits_.max_accel, limits_.max_accel);
}

}  // namespace kfs
