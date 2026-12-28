#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "kfs/angle.hpp"
#include "kfs/scenario.hpp"
#include "kfs/vehicle.hpp"

namespace kfs {

/// Follows the orders of a course within the limits of the vehicle.
///
/// - goto ends within arrival_radius of the point, turn within heading_tolerance of the heading.
/// - Whoever has turned by give_up_turn in one direction since the order began circles around the target and will never
///   arrive. The driver then goes on with the next order.
/// - After the last order the vehicle brakes to standstill.
class Driver {
public:
    static constexpr double arrival_radius = 1.5;                  // m
    static constexpr double heading_tolerance = to_radians(0.5);
    static constexpr double give_up_turn = to_radians(450.0);

    explicit Driver(const Scenario& scenario);

    /// Sets the steering of `state` for the next `seconds` and returns the acceleration for that time.
    double steer(VehicleState& state, double seconds);

    /// The order that was given up in the last call of steer(), if any.
    std::optional<std::size_t> given_up() const { return given_up_; }

private:
    bool done(const Order& order, const VehicleState& state) const;

    VehicleSettings limits_;
    std::vector<Order> course_;
    std::size_t current_ = 0;
    double turned_before_ = 0.0;  // when the current order began
    double waited_ = 0.0;         // time spent on the current order; for stop only the time at standstill
    bool fresh_ = true;           // the current order has not been looked at yet
    std::optional<std::size_t> given_up_;
};

}  // namespace kfs
