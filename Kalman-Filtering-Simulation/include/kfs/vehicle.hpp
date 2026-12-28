#pragma once

namespace kfs {

/// The true state of the vehicle: the middle of the rear axle, x to the right, y up, headings counter-clockwise from x.
struct VehicleState {
    double x = 0.0;
    double y = 0.0;
    double heading = 0.0;  ///< -pi < heading <= pi
    double speed = 0.0;    ///< negative in reverse
    double steering = 0.0; ///< angle of the front wheels, positive to the left
    double turned = 0.0;   ///< all changes of the heading added up, which may be many full circles
};

/// Kinematic bicycle model: turn rate = speed * tan(steering) / wheelbase, no sideways slip.
///
/// Moves for `seconds` with constant acceleration and the steering angle of `state`. The path is then an exact arc of a
/// circle, however long the step is.
VehicleState moved(const VehicleState& state, double wheelbase, double acceleration, double seconds);

}  // namespace kfs
