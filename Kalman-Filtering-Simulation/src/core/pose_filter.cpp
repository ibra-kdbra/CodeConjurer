#include "pose_filter.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "conditioning.hpp"
#include "kfs/angle.hpp"
#include "unscented.hpp"

namespace kfs {
namespace {

constexpr double closest_beacon = 1.0;       // m
constexpr double silence = 2.5;              // gyro samples that may be missing before its last value is dropped
constexpr double clear_lead = 8.0;           // how much better the best beacon must be than the second
constexpr int patience_with_scans = 15;      // useless scans in a row

// Sigma points lie sqrt(5) standard deviations away from the mean. For a heading this doubtful they would reach far
// around the circle, where they look like small errors again: the filter would claim to know its position while it
// drives into an unknown direction.
constexpr double widest_heading_for_points = 0.8;  // rad

Gaussian<state_size> predicted_by_tangent(const Gaussian<state_size>& state, TurnInput turn, double seconds) {
    const StateMatrix f = propagation_jacobian(state.mean, turn, seconds);
    return {propagated(state.mean, turn, seconds), f * state.covariance * f.transpose()};
}

Linearised<state_size, 2> linearised_by_tangent(const Gaussian<state_size>& state, const Eigen::Vector2d& beacon,
                                                const Vector<2>& view, const Matrix<2>& noise) {
    Vector<2> innovation = view - view_of(state.mean, beacon);
    innovation[1] = wrap_angle(innovation[1]);
    return {innovation, view_jacobian(state.mean, beacon), noise};
}

/// Normalised square of an error whose component `iheading` is a direction. An error of 170 degrees may just as well be
/// one of -190. Only the covariance knows which it is, because a wrong gyro offset has turned the estimate in one
/// direction, so the more likely reading counts. As long as the heading is known well, this is the wrapped error.
template <int N>
double normalised_square_of_directions(const Vector<N>& error, const Matrix<N>& covariance) {
    const Eigen::LLT<Matrix<N>> factor = cholesky<N>(covariance, "the state covariance");
    const Vector<N> e = factor.matrixL().solve(error);
    const Vector<N> turn = factor.matrixL().solve(Vector<N>(2.0 * pi * Vector<N>::Unit(iheading)));
    const double turns = std::floor(-turn.dot(e) / turn.squaredNorm());  // the best number of turns lies at or above
    return std::min((e + turns * turn).squaredNorm(), (e + (turns + 1.0) * turn).squaredNorm());
}

bool heading_is_too_wide_for_points(const Gaussian<state_size>& state) {
    return state.covariance(iheading, iheading) > widest_heading_for_points * widest_heading_for_points;
}

}  // namespace

PoseFilter::PoseFilter(const FilterConfig& config)
    : config_(config), gate_limit_(chi_square_limit_2(config.gate_probability)), finder_(config) {
    scan_noise_ = Vector<2>(config.range_noise * config.range_noise, config.bearing_noise * config.bearing_noise)
                      .asDiagonal();
    if (!config.start) return;
    const FilterConfig::Start& start = *config.start;
    Gaussian<state_size> state;
    state.mean << start.position, wrap_angle(start.heading), start.speed, 0.0;
    State sd;
    sd << start.position_sd, start.position_sd, start.heading_sd, start.speed_sd, config.offset_sd;
    state.covariance = sd.cwiseAbs2().asDiagonal();
    state_ = state;
}

bool PoseFilter::gyro_is_silent(double time) const {
    return !config_.gyro_rate || time - last_gyro_time_ > silence / *config_.gyro_rate;
}

void PoseFilter::predict(double seconds, TurnInput turn) {
    // A gyro that has stopped is as good as none: go straight on, but with much larger doubts about the heading.
    finder_.move(turn.rate, seconds);
    if (!state_) return;
    NoiseDensity density;
    density.speed = config_.speed_noise * config_.speed_noise;
    density.offset = config_.offset_walk * config_.offset_walk;
    if (turn.measured) {
        // Independent errors of n samples per second add up to a random walk of the heading.
        density.turn = config_.turn_noise * config_.turn_noise +
                       config_.gyro_noise * config_.gyro_noise / *config_.gyro_rate;
    } else {
        density.turn = config_.free_turn_noise * config_.free_turn_noise;
    }
    const StateMatrix noise = process_noise(state_->mean, turn, density, seconds);
    *state_ = predicted(*state_, turn, seconds);
    state_->covariance += noise;
    make_symmetric<state_size>(state_->covariance);
}

void PoseFilter::advance(double time) {
    const double seconds = time - time_;
    if (!(seconds > 0.0) || !std::isfinite(seconds)) return;
    const TurnInput turn = gyro_is_silent(time) ? TurnInput{} : TurnInput{last_rate_, true};
    predict(seconds, turn);
    turned_since_gyro_ += turn.rate * seconds;
    time_ = time;
}

Judgement PoseFilter::gyro(double time, double rate) {
    if (!is_measurement(rate) || !config_.gyro_rate) {
        advance(time);
        return {is_measurement(rate) ? Verdict::ignored : Verdict::invalid, std::nullopt, 0};
    }
    const double seconds = time - time_;
    if (seconds > 0.0 && std::isfinite(seconds)) {
        // The sample is the mean since the previous one. If other sensors came in between, part of that time has been
        // predicted with the old value; the rest makes up for the difference, so the heading at the end is right.
        const bool whole = !gyro_is_silent(time);
        const double rest = whole ? (rate * (time - last_gyro_time_) - turned_since_gyro_) / seconds : rate;
        predict(seconds, {rest, true});
        time_ = time;
    } else if (time_ > last_gyro_time_ && !gyro_is_silent(time_)) {
        // Another sensor of the same moment was faster, so all of the interval has been predicted with the old value.
        const double missing = rate * (time_ - last_gyro_time_) - turned_since_gyro_;
        finder_.turn(missing);
        if (state_) state_->mean[iheading] = wrap_angle(state_->mean[iheading] + missing);
    }
    last_rate_ = rate;
    last_gyro_time_ = time_;
    turned_since_gyro_ = 0.0;
    return {Verdict::used, std::nullopt, 0};
}

void PoseFilter::start_over(std::size_t fixes_to_keep) {
    finder_.fixes().keep_last(fixes_to_keep);
    watch_.reset();
    scan_used_ = scan_refused_ = 0;
    useless_scans_ = 0;
    state_.reset();
    ++restarts_;
    state_ = finder_.from_fixes();
}

Judgement PoseFilter::gps(double time, Eigen::Vector2d position) {
    advance(time);
    if (!is_measurement(position.x()) || !is_measurement(position.y())) return {Verdict::invalid, std::nullopt, 0};
    finder_.add_fix(time_, position);
    if (!state_) {
        state_ = finder_.from_fixes();
        return {Verdict::starting, std::nullopt, 0};
    }
    Linearised<state_size, 2> measurement;
    measurement.innovation = position - state_->mean.head<2>();
    measurement.jacobian = Matrix<2, state_size>::Identity();
    measurement.noise = Matrix<2>::Identity() * config_.gps_noise * config_.gps_noise;
    const KalmanUpdate<state_size, 2> update(*state_, measurement);
    if (config_.gate && update.nis() > gate_limit_) {
        Fix fix;
        fix.time = time_;
        fix.position = position;
        // Beacons that fit are a witness for the estimate and against the receiver.
        if (watch_.rejected(fix, finder_.fixes()) && scan_used_ <= scan_refused_) start_over(FixWatch::patience);
        return {Verdict::rejected, update.nis(), 0};
    }
    update.apply(*state_);
    state_->mean[iheading] = wrap_angle(state_->mean[iheading]);
    watch_.accepted();
    scan_used_ = scan_refused_ = 0;
    return {Verdict::used, update.nis(), 0};
}

bool PoseFilter::too_close(const Eigen::Vector2d& beacon) const {
    const double doubt = 3.0 * std::sqrt(std::max(state_->covariance(ix, ix), state_->covariance(iy, iy)));
    return (beacon - state_->mean.head<2>()).norm() < std::max(closest_beacon, doubt);
}

KalmanUpdate<state_size, 2> PoseFilter::compare(const Detection& detection, const Eigen::Vector2d& beacon) const {
    return {*state_, linearised(*state_, beacon, {detection.range, detection.bearing}, scan_noise_)};
}

Judgement PoseFilter::judge_known(const Detection& detection) {
    if (detection.beacon < 1 || detection.beacon > config_.beacons.size()) {
        return {Verdict::unknown, std::nullopt, 0};
    }
    const Eigen::Vector2d& beacon = config_.beacons[detection.beacon - 1];
    if (too_close(beacon)) return {Verdict::too_close, std::nullopt, detection.beacon};
    const KalmanUpdate<state_size, 2> update = compare(detection, beacon);
    if (config_.gate && update.nis() > gate_limit_) return {Verdict::rejected, update.nis(), detection.beacon};
    update.apply(*state_);
    state_->mean[iheading] = wrap_angle(state_->mean[iheading]);
    return {Verdict::used, update.nis(), detection.beacon};
}

void PoseFilter::assign_beacons(const std::vector<Detection>& detections, std::vector<Judgement>& judgements) {
    std::vector<bool> taken(config_.beacons.size() + 1, false);
    // A second round for the detections that were ambiguous: by then the others have made the estimate better.
    for (int round = 0; round < 2; ++round) {
        const double doubt = std::sqrt(state_->covariance(ix, ix) + state_->covariance(iy, iy));
        const double reach = 5.0 * (config_.range_noise + doubt);
        struct Expected {
            std::size_t beacon;
            double distance;
            Vector<2> view;
            KalmanUpdate<state_size, 2> update;
            double log_determinant;
        };
        std::vector<Expected> near;
        for (std::size_t b = 1; b <= config_.beacons.size(); ++b) {
            const double distance = (config_.beacons[b - 1] - state_->mean.head<2>()).norm();
            if (!taken[b] && distance <= config_.scan_range + reach && !too_close(config_.beacons[b - 1])) {
                // The view and its uncertainty are the same for all detections; an echo at zero shows them.
                const KalmanUpdate<state_size, 2> update = compare({0.0, 0.0, b}, config_.beacons[b - 1]);
                near.push_back({b, distance, -update.innovation(), update, update.log_determinant()});
            }
        }
        std::sort(near.begin(), near.end(),
                  [](const Expected& a, const Expected& b) { return a.distance < b.distance; });
        std::vector<Candidate> clear;
        for (std::size_t d = 0; d < detections.size(); ++d) {
            if (judgements[d].verdict != Verdict::unassigned) continue;
            // Mahalanobis distance plus the logarithm of the determinant: the likelihood of each beacon.
            Candidate best{d, 0, 0.0};
            double best_cost = std::numeric_limits<double>::infinity();
            double second_cost = std::numeric_limits<double>::infinity();
            const double range = detections[d].range;
            auto expected_at = std::lower_bound(near.begin(), near.end(), range - reach,
                                                [](const Expected& e, double limit) { return e.distance < limit; });
            for (; expected_at != near.end() && expected_at->distance <= range + reach; ++expected_at) {
                const Expected& expected = *expected_at;
                const double nis = expected.update.nis_of({range - expected.view[0],
                                                           wrap_angle(detections[d].bearing - expected.view[1])});
                const double cost = nis + expected.log_determinant;
                if (cost < best_cost) {
                    second_cost = best_cost;
                    best_cost = cost;
                    best.beacon = expected.beacon;
                    best.nis = nis;
                } else {
                    second_cost = std::min(second_cost, cost);
                }
            }
            const bool plausible = best.beacon != 0 && (!config_.gate || best.nis <= gate_limit_);
            if (plausible && second_cost - best_cost >= clear_lead) clear.push_back(best);
        }
        std::sort(clear.begin(), clear.end(), [](const Candidate& a, const Candidate& b) {
            return a.nis != b.nis ? a.nis < b.nis : a.detection < b.detection;
        });
        for (const Candidate& candidate : clear) {
            if (taken[candidate.beacon]) continue;
            Detection known = detections[candidate.detection];
            known.beacon = candidate.beacon;
            const Judgement judgement = judge_known(known);
            if (judgement.verdict != Verdict::used) continue;
            taken[candidate.beacon] = true;
            judgements[candidate.detection] = judgement;
        }
    }
}

std::vector<Judgement> PoseFilter::scan(double time, const std::vector<Detection>& detections) {
    advance(time);
    std::vector<Judgement> judgements(detections.size(), Judgement{Verdict::unassigned, std::nullopt, 0});
    for (std::size_t d = 0; d < detections.size(); ++d) {
        const bool valid = is_measurement(detections[d].range) && is_measurement(detections[d].bearing) &&
                           detections[d].range > 0.0;
        if (!valid) judgements[d].verdict = Verdict::invalid;
    }
    if (!state_) {
        for (Judgement& judgement : judgements) {
            if (judgement.verdict != Verdict::invalid) judgement.verdict = Verdict::starting;
        }
        state_ = finder_.from_scan(time_, detections);
        return judgements;
    }
    if (config_.scan_has_identity) {
        for (std::size_t d = 0; d < detections.size(); ++d) {
            if (judgements[d].verdict != Verdict::invalid) judgements[d] = judge_known(detections[d]);
        }
    } else {
        assign_beacons(detections, judgements);
    }

    std::size_t used = 0;
    std::size_t refused = 0;
    std::size_t too_close = 0;
    for (const Judgement& judgement : judgements) {
        if (judgement.verdict == Verdict::used) ++used;
        if (judgement.verdict == Verdict::rejected || judgement.verdict == Verdict::unassigned) ++refused;
        if (judgement.verdict == Verdict::too_close) ++too_close;
    }
    scan_used_ += used;
    scan_refused_ += refused;
    if (used > 0) {
        useless_scans_ = 0;
    } else if (refused >= 2 && ++useless_scans_ >= patience_with_scans && config_.gate) {
        start_over(0);  // the beacons say that this is not the place
    }
    if (used == 0 && too_close > 0) {
        // The position is so doubtful that every beacon in reach may be right beside the vehicle. A scan that shows the
        // place without any help from the estimate is then worth more than the estimate.
        if (const std::optional<Gaussian<state_size>> found = finder_.from_scan(time_, detections)) {
            start_over(0);
            state_ = found;
        }
    }
    return judgements;
}

std::optional<Estimate> PoseFilter::estimate() const {
    if (!state_) return std::nullopt;
    const State& m = state_->mean;
    const State sd = state_->covariance.diagonal().cwiseSqrt();
    Estimate e;
    e.x = m[ix];
    e.y = m[iy];
    e.heading = m[iheading];
    e.speed = m[ispeed];
    e.sd_x = sd[ix];
    e.sd_y = sd[iy];
    e.sd_heading = sd[iheading];
    e.sd_speed = sd[ispeed];
    if (config_.gyro_rate) {
        e.gyro_offset = m[ioffset];
        e.sd_gyro_offset = sd[ioffset];
    }
    e.position_covariance = state_->covariance.topLeftCorner<2, 2>();
    return e;
}

double PoseFilter::nees(const Truth& truth) const {
    State error;
    error << truth.x, truth.y, truth.heading, truth.speed, truth.gyro_offset;
    error -= state_->mean;
    error[iheading] = wrap_angle(error[iheading]);
    if (config_.gyro_rate) return normalised_square_of_directions<state_size>(error, state_->covariance);
    // Without a gyro the last component means nothing.
    return normalised_square_of_directions<4>(error.head<4>(), state_->covariance.topLeftCorner<4, 4>());
}

double PoseFilter::conditioning() const { return smallest_correlation_eigenvalue<state_size>(state_->covariance); }

// ---------------------------------------------------------------------------------------------------------------------

Gaussian<state_size> ExtendedFilter::predicted(const Gaussian<state_size>& state, TurnInput turn,
                                               double seconds) const {
    return predicted_by_tangent(state, turn, seconds);
}

Linearised<state_size, 2> ExtendedFilter::linearised(const Gaussian<state_size>& state, const Eigen::Vector2d& beacon,
                                                     const Vector<2>& view, const Matrix<2>& noise) const {
    return linearised_by_tangent(state, beacon, view, noise);
}

Gaussian<state_size> UnscentedFilter::predicted(const Gaussian<state_size>& state, TurnInput turn,
                                                double seconds) const {
    if (heading_is_too_wide_for_points(state)) return predicted_by_tangent(state, turn, seconds);
    return unscented_transform<state_size, state_size>(
               state, [&](const State& point) { return propagated(point, turn, seconds); }, iheading)
        .result;
}

Linearised<state_size, 2> UnscentedFilter::linearised(const Gaussian<state_size>& state,
                                                      const Eigen::Vector2d& beacon, const Vector<2>& view,
                                                      const Matrix<2>& noise) const {
    if (heading_is_too_wide_for_points(state)) return linearised_by_tangent(state, beacon, view, noise);
    return unscented_linearisation<state_size, 2>(
        state, [&](const State& point) { return view_of(point, beacon); }, 1, view, noise);
}

}  // namespace kfs
