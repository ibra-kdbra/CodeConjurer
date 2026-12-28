#include "motion_model.hpp"

#include <cmath>

#include "arc.hpp"
#include "kfs/angle.hpp"

namespace kfs {
namespace {

double turn_rate(const State& state, TurnInput turn) { return turn.measured ? turn.rate - state[ioffset] : 0.0; }

}  // namespace

State propagated(const State& state, TurnInput turn, double seconds) {
    const double angle = turn_rate(state, turn) * seconds;
    const double chord = state[ispeed] * seconds * sinc(0.5 * angle);
    const double direction = state[iheading] + 0.5 * angle;
    State next = state;
    next[ix] += chord * std::cos(direction);
    next[iy] += chord * std::sin(direction);
    next[iheading] = wrap_angle(state[iheading] + angle);
    return next;
}

StateMatrix propagation_jacobian(const State& state, TurnInput turn, double seconds) {
    const double half = 0.5 * turn_rate(state, turn) * seconds;
    const double direction = state[iheading] + half;
    const double c = std::cos(direction);
    const double s = std::sin(direction);
    const double way = state[ispeed] * seconds;
    StateMatrix f = StateMatrix::Identity();
    f(ix, iheading) = -way * sinc(half) * s;
    f(iy, iheading) = way * sinc(half) * c;
    f(ix, ispeed) = seconds * sinc(half) * c;
    f(iy, ispeed) = seconds * sinc(half) * s;
    if (turn.measured) {
        // A larger offset means a smaller turn rate, hence the minus signs.
        f(ix, ioffset) = -0.5 * seconds * way * (sinc_slope(half) * c - sinc(half) * s);
        f(iy, ioffset) = -0.5 * seconds * way * (sinc_slope(half) * s + sinc(half) * c);
        f(iheading, ioffset) = -seconds;
    }
    return f;
}

StateMatrix process_noise(const State& state, TurnInput turn, const NoiseDensity& density, double seconds) {
    // A disturbance that happens while `rest` of the time is left reaches the end like any other error: through the
    // Jacobian of the motion from there on. Integrated over the interval with three-point Gauss-Legendre quadrature,
    // which is exact on a straight line, where the integrand is a polynomial of degree 4.
    constexpr double nodes[3] = {-0.77459666924148338, 0.0, 0.77459666924148338};
    constexpr double weights[3] = {5.0 / 18.0, 8.0 / 18.0, 5.0 / 18.0};
    StateMatrix q = StateMatrix::Zero();
    for (int i = 0; i < 3; ++i) {
        const double rest = 0.5 * seconds * (1.0 + nodes[i]);
        const StateMatrix f = propagation_jacobian(propagated(state, turn, seconds - rest), turn, rest);
        q += weights[i] * seconds *
             (density.speed * f.col(ispeed) * f.col(ispeed).transpose() +
              density.turn * f.col(iheading) * f.col(iheading).transpose() +
              density.offset * f.col(ioffset) * f.col(ioffset).transpose());
    }
    return q;
}

Vector<2> view_of(const State& state, const Eigen::Vector2d& beacon) {
    const double dx = beacon.x() - state[ix];
    const double dy = beacon.y() - state[iy];
    return {std::hypot(dx, dy), wrap_angle(std::atan2(dy, dx) - state[iheading])};
}

Matrix<2, state_size> view_jacobian(const State& state, const Eigen::Vector2d& beacon) {
    const double dx = beacon.x() - state[ix];
    const double dy = beacon.y() - state[iy];
    const double range = std::hypot(dx, dy);
    const double square = range * range;
    Matrix<2, state_size> h;
    h << -dx / range, -dy / range, 0.0, 0.0, 0.0,  //
        dy / square, -dx / square, -1.0, 0.0, 0.0;
    return h;
}

}  // namespace kfs
