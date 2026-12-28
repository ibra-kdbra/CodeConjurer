#include "linear_filter.hpp"

#include <algorithm>
#include <cmath>

#include "conditioning.hpp"
#include "kfs/angle.hpp"

namespace kfs {
namespace {

// How long the vehicle keeps going straight or keeps manoeuvring on average.
constexpr double steady_seconds = 20.0;
constexpr double agile_seconds = 8.0;

Linearised<4, 2> position_measurement(const Gaussian<4>& state, const Eigen::Vector2d& position, double noise) {
    Linearised<4, 2> measurement;
    measurement.innovation = position - state.mean.head<2>();
    measurement.jacobian = Matrix<2, 4>::Identity();
    measurement.noise = Matrix<2>::Identity() * noise * noise;
    return measurement;
}

}  // namespace

LinearFilter::LinearFilter(const FilterConfig& config) : config_(config), fixes_(config.gps_noise, config.max_speed) {
    if (!config.start) return;
    const FilterConfig::Start& given = *config.start;
    const double c = std::cos(given.heading);
    const double s = std::sin(given.heading);
    Gaussian<4> state;
    state.mean << given.position, given.speed * c, given.speed * s;
    // Along the heading the velocity is as uncertain as the speed, across it as the direction makes it.
    const double across = std::max(std::abs(given.speed), given.speed_sd) * given.heading_sd;
    Matrix<2> rotation;
    rotation << c, -s, s, c;
    const Vector<2> variances(given.speed_sd * given.speed_sd, across * across);
    state.covariance.setZero();
    state.covariance.topLeftCorner<2, 2>() = Matrix<2>::Identity() * given.position_sd * given.position_sd;
    state.covariance.bottomRightCorner<2, 2>() = rotation * variances.asDiagonal() * rotation.transpose();
    make_symmetric<4>(state.covariance);
    start(state);
}

void LinearFilter::start(const Gaussian<4>& state) {
    at_fix_ = {{config_.steady_velocity_noise, 0.5, state}, {config_.velocity_noise, 0.5, state}};
    if (config_.steady_velocity_noise == config_.velocity_noise) at_fix_ = {{config_.velocity_noise, 1.0, state}};
    fix_time_ = time_;
    modes_ = at_fix_;
}

/// The vehicle may have changed its way of driving during `seconds`. Each mode starts from the mixture of all modes
/// that can have led to it.
LinearFilter::Modes LinearFilter::mixed(const Modes& modes, double seconds) {
    if (modes.size() < 2) return modes;
    const double to_agile = 1.0 - std::exp(-seconds / steady_seconds);
    const double to_steady = 1.0 - std::exp(-seconds / agile_seconds);
    const double change[2][2] = {{1.0 - to_agile, to_agile}, {to_steady, 1.0 - to_steady}};
    Modes result = modes;
    for (std::size_t to = 0; to < 2; ++to) {
        const double from[2] = {modes[0].weight * change[0][to], modes[1].weight * change[1][to]};
        const double weight = from[0] + from[1];
        if (!(weight > 0.0)) continue;  // impossible mode, whose state does not matter
        Modes sources = modes;
        sources[0].weight = from[0] / weight;
        sources[1].weight = from[1] / weight;
        result[to].weight = weight;
        result[to].state = combined(sources);
    }
    return result;
}

/// The normal distribution with the mean and the covariance of the mixture.
Gaussian<4> LinearFilter::combined(const Modes& modes) {
    if (modes.size() == 1) return modes[0].state;
    Gaussian<4> result;
    result.covariance.setZero();
    for (const Mode& mode : modes) result.mean += mode.weight * mode.state.mean;
    for (const Mode& mode : modes) {
        const Vector<4> apart = mode.state.mean - result.mean;
        result.covariance += mode.weight * (mode.state.covariance + apart * apart.transpose());
    }
    make_symmetric<4>(result.covariance);
    return result;
}

void LinearFilter::advance(double time) {
    if (!(time > time_) || !std::isfinite(time)) return;
    time_ = time;
    if (at_fix_.empty()) return;
    // Always from the last fix, so the result does not depend on how often somebody asks.
    const double seconds = time_ - fix_time_;
    modes_ = mixed(at_fix_, seconds);
    Matrix<4> f = Matrix<4>::Identity();
    f(0, 2) = f(1, 3) = seconds;
    for (Mode& mode : modes_) {
        const double density = mode.noise * mode.noise;
        Matrix<4> q = Matrix<4>::Zero();
        q.topLeftCorner<2, 2>() = Matrix<2>::Identity() * density * seconds * seconds * seconds / 3.0;
        q.topRightCorner<2, 2>() = Matrix<2>::Identity() * density * seconds * seconds / 2.0;
        q.bottomLeftCorner<2, 2>() = q.topRightCorner<2, 2>();
        q.bottomRightCorner<2, 2>() = Matrix<2>::Identity() * density * seconds;
        mode.state.mean = f * mode.state.mean;
        mode.state.covariance = (f * mode.state.covariance * f.transpose() + q).eval();
        make_symmetric<4>(mode.state.covariance);
    }
}

Judgement LinearFilter::gyro(double time, double) {
    advance(time);
    return {};
}

std::vector<Judgement> LinearFilter::scan(double time, const std::vector<Detection>& detections) {
    advance(time);
    return std::vector<Judgement>(detections.size());
}

Judgement LinearFilter::gps(double time, Eigen::Vector2d position) {
    advance(time);
    if (!is_measurement(position.x()) || !is_measurement(position.y())) return {Verdict::invalid, std::nullopt, 0};
    Fix fix;
    fix.time = time_;
    fix.position = position;
    fixes_.add(fix);
    if (modes_.empty()) {
        start_from_fixes();
        return {Verdict::starting, std::nullopt, 0};
    }
    // The agile mode expects the wider range of fixes. It decides, or the first fixes of a sudden manoeuvre would be
    // refused while the steady mode still dominates.
    const Gaussian<4>& widest = modes_.back().state;
    const double nis = KalmanUpdate<4, 2>(widest, position_measurement(widest, position, config_.gps_noise)).nis();
    if (config_.gate && nis > chi_square_limit_2(config_.gate_probability)) {
        if (watch_.rejected(fix, fixes_)) {
            fixes_.keep_last(watch_.streak());
            watch_.reset();
            modes_.clear();
            at_fix_.clear();
            ++restarts_;
            start_from_fixes();
        }
        return {Verdict::rejected, nis, 0};
    }

    // Each mode learns from the fix; the one that expected it more gains weight. Logarithms, because the likelihood of
    // an absurd fix is too small for a number.
    std::vector<double> logs;
    for (Mode& mode : modes_) {
        const KalmanUpdate<4, 2> update(mode.state, position_measurement(mode.state, position, config_.gps_noise));
        logs.push_back(std::log(mode.weight) - 0.5 * (update.nis() + update.log_determinant()));
        update.apply(mode.state);
    }
    const double largest = *std::max_element(logs.begin(), logs.end());
    double sum = 0.0;
    for (const double value : logs) sum += std::exp(value - largest);
    for (std::size_t i = 0; i < modes_.size(); ++i) modes_[i].weight = std::exp(logs[i] - largest) / sum;
    at_fix_ = modes_;
    fix_time_ = time_;
    watch_.accepted();
    return {Verdict::used, nis, 0};
}

void LinearFilter::start_from_fixes() {
    // Two-point differencing (Bar-Shalom et al., section 5.5.3) with the last two fixes that agree.
    const std::vector<Fix> chain = fixes_.chain();
    if (chain.size() < 2) return;
    const double seconds = chain[0].time - chain[1].time;
    if (!(seconds > 0.0)) return;
    const Eigen::Vector2d velocity = (chain[0].position - chain[1].position) / seconds;
    const double variance = config_.gps_noise * config_.gps_noise;
    const double density = config_.velocity_noise * config_.velocity_noise;
    Gaussian<4> state;
    state.mean << chain[0].position, velocity;
    state.covariance.setZero();
    state.covariance.topLeftCorner<2, 2>() = Matrix<2>::Identity() * variance;
    state.covariance.topRightCorner<2, 2>() = Matrix<2>::Identity() * variance / seconds;
    state.covariance.bottomLeftCorner<2, 2>() = state.covariance.topRightCorner<2, 2>();
    state.covariance.bottomRightCorner<2, 2>() =
        Matrix<2>::Identity() * (2.0 * variance / (seconds * seconds) + density * seconds / 3.0);
    start(state);
}

std::optional<Estimate> LinearFilter::estimate() const {
    if (modes_.empty()) return std::nullopt;
    const Gaussian<4> state = combined(modes_);
    const Vector<4>& m = state.mean;
    const Matrix<4>& p = state.covariance;
    Estimate e;
    e.x = m[0];
    e.y = m[1];
    e.speed = std::hypot(m[2], m[3]);
    e.sd_x = std::sqrt(p(0, 0));
    e.sd_y = std::sqrt(p(1, 1));
    e.position_covariance = p.topLeftCorner<2, 2>();
    // Along the direction of travel, or along x if there is none.
    const Vector<2> along = e.speed > 0.0 ? Vector<2>(m[2] / e.speed, m[3] / e.speed) : Vector<2>(1.0, 0.0);
    const Vector<2> across(-along[1], along[0]);
    const Matrix<2> v = p.bottomRightCorner<2, 2>();
    e.sd_speed = std::sqrt(along.dot(v * along));
    if (e.speed >= slowest_with_heading) {
        e.heading = wrap_angle(std::atan2(m[3], m[2]));
        e.sd_heading = std::min(std::sqrt(across.dot(v * across)) / e.speed, pi);
    }
    return e;
}

double LinearFilter::nees(const Truth& truth) const {
    const Gaussian<4> state = combined(modes_);
    Vector<4> error(truth.x, truth.y, truth.speed * std::cos(truth.heading), truth.speed * std::sin(truth.heading));
    error -= state.mean;
    return normalised_square<4>(error, state.covariance, "the state covariance");
}

double LinearFilter::conditioning() const { return smallest_correlation_eigenvalue<4>(combined(modes_).covariance); }

}  // namespace kfs
