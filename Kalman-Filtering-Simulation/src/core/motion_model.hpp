#pragma once

#include "gaussian.hpp"

namespace kfs {

/// State of the extended and the unscented filter: position, heading, speed, gyro offset.
enum StateIndex { ix = 0, iy = 1, iheading = 2, ispeed = 3, ioffset = 4 };
constexpr int state_size = 5;
using State = Vector<state_size>;
using StateMatrix = Matrix<state_size>;

/// The turn rate that drives a prediction.
struct TurnInput {
    double rate = 0.0;
    bool measured = false;  ///< true: contains the gyro offset, which the state then has to take off
};

/// Where the vehicle is after `seconds` at constant speed and turn rate.
State propagated(const State& state, TurnInput turn, double seconds);

/// The derivative of propagated() with respect to the state.
StateMatrix propagation_jacobian(const State& state, TurnInput turn, double seconds);

/// Variances that gather per second.
struct NoiseDensity {
    double speed = 0.0;
    double turn = 0.0;
    double offset = 0.0;
};

/// The covariance of the errors that arise during `seconds`: random accelerations, turns and offset changes, and what
/// they do to the other components until the end of that time.
StateMatrix process_noise(const State& state, TurnInput turn, const NoiseDensity& density, double seconds);

/// Range and bearing of a beacon, seen from the vehicle.
Vector<2> view_of(const State& state, const Eigen::Vector2d& beacon);

/// The derivative of view_of() with respect to the state.
Matrix<2, state_size> view_jacobian(const State& state, const Eigen::Vector2d& beacon);

}  // namespace kfs
