#include "start_finder.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

#include "arc.hpp"
#include "kfs/angle.hpp"

namespace kfs {
namespace {

using Complex = std::complex<double>;

constexpr double offset_change = 1e-3;     // rad/s, between the two versions of the path
constexpr double good_heading_sd = 0.25;   // rad, precise enough to linearise around
constexpr std::size_t fewest_fixes = 3;    // two for the line, one that confirms it
constexpr double quick_start = 5.0;        // fixes, after which a start needs more and more evidence

// Limits for the search over pairs of detections and pairs of beacons, whose effort grows with the fourth power.
constexpr std::size_t most_candidates = 80;
constexpr std::size_t most_detections = 24;
constexpr std::size_t most_trials = 5'000;  // 100 starts of the hard course needed 413 in the median, 3625 at most

Complex as_complex(const Eigen::Vector2d& v) { return {v.x(), v.y()}; }

/// Least squares fit of position = shift + factor * path with complex numbers: the factor rotates and stretches.
class PathFit {
public:
    explicit PathFit(int version) : version_(version) {}

    void add(const Fix& fix) {
        const Complex path = as_complex(fix.path[version_]);
        const Complex position = as_complex(fix.position);
        // Relative to the first fix, because sums of squares far from the origin lose digits.
        if (count_ == 0) {
            path_origin_ = path;
            position_origin_ = position;
        }
        const Complex w = path - path_origin_;
        const Complex z = position - position_origin_;
        ++count_;
        sum_w_ += w;
        sum_z_ += z;
        sum_ww_ += std::norm(w);
        sum_zz_ += std::norm(z);
        sum_wz_ += std::conj(w) * z;
    }

    double count() const { return static_cast<double>(count_); }
    double spread() const { return sum_ww_ - std::norm(sum_w_) / count(); }
    Complex factor() const { return (sum_wz_ - std::conj(sum_w_) * sum_z_ / count()) / spread(); }
    double residual() const {
        return std::max(0.0, sum_zz_ - std::norm(sum_z_) / count() - std::norm(factor()) * spread());
    }
    Complex mean_position() const { return position_origin_ + sum_z_ / count(); }
    /// The path of `fix` relative to the middle of all.
    Complex path_from_middle(const Fix& fix) const {
        return as_complex(fix.path[version_]) - path_origin_ - sum_w_ / count();
    }

private:
    int version_;
    int count_ = 0;
    Complex path_origin_, position_origin_;
    Complex sum_w_, sum_z_, sum_wz_;
    double sum_ww_ = 0.0;
    double sum_zz_ = 0.0;
};

bool detections_are_many(const std::vector<Detection>& detections) { return detections.size() > most_detections; }

/// Evenly spread over the whole scan.
std::vector<Detection> thinned(const std::vector<Detection>& detections) {
    std::vector<Detection> some;
    for (std::size_t i = 0; i < most_detections; ++i) {
        some.push_back(detections[i * detections.size() / most_detections]);
    }
    return some;
}

/// The state at `last` according to a fit.
State state_from(const PathFit& fit, const Fix& last, int version, bool backwards) {
    const Complex factor = fit.factor();
    const Complex position = fit.mean_position() + factor * fit.path_from_middle(last);
    State state;
    state << position.real(), position.imag(),
        wrap_angle(std::arg(factor) + last.turned[version] + (backwards ? pi : 0.0)),
        backwards ? -std::abs(factor) : std::abs(factor), 0.0;
    return state;
}

}  // namespace

StartFinder::StartFinder(const FilterConfig& config) : config_(config), fixes_(config.gps_noise, config.max_speed) {}

void StartFinder::move(double turn_rate, double seconds) {
    for (int version = 0; version < 2; ++version) {
        const double angle = config_.gyro_rate ? (turn_rate - version * offset_change) * seconds : 0.0;
        const double chord = seconds * sinc(0.5 * angle);
        const double direction = now_.turned[version] + 0.5 * angle;
        now_.path[version] += chord * Eigen::Vector2d(std::cos(direction), std::sin(direction));
        now_.turned[version] += angle;
    }
}

void StartFinder::turn(double angle) {
    for (double& turned : now_.turned) turned += angle;
}

void StartFinder::add_fix(double time, const Eigen::Vector2d& position) {
    now_.time = time;
    now_.position = position;
    fixes_.add(now_);
}

std::optional<Gaussian<state_size>> StartFinder::from_fixes() const {
    const std::vector<Fix> chain = fixes_.chain();
    const double variance = config_.gps_noise * config_.gps_noise;
    PathFit fit(0);
    PathFit other_offset(1);
    double seconds = 0.0;
    // The noise of a standing vehicle looks like travel now and then, with a probability of exp(-evidence / 2) for each
    // look at the fixes. The limit rises with the number of looks, so that all of them together stay below some percent
    // however long the vehicle stands. The smallest one belongs to the first condition, a well known heading.
    const double needed = 1.0 / (good_heading_sd * good_heading_sd) +
                          4.0 * std::log(std::max(1.0, static_cast<double>(fixes_.seen()) / quick_start));
    bool found = false;
    // As few fixes as possible, because the fit takes the speed for constant.
    for (std::size_t i = 0; i < chain.size() && !found; ++i) {
        fit.add(chain[i]);
        other_offset.add(chain[i]);
        seconds = chain.front().time - chain[i].time;
        if (i + 1 < fewest_fixes || fit.spread() <= 0.0) continue;
        const double evidence = std::norm(fit.factor()) * fit.spread() / variance;
        found = evidence > needed;
    }
    if (!found) return std::nullopt;

    const Complex factor = fit.factor();
    const double speed = std::abs(factor);
    if (speed > 1.2 * config_.max_speed + 3.0 * std::sqrt(variance / fit.spread())) return std::nullopt;

    // The squared residuals follow a chi-square distribution. Changes of speed on the way add their part.
    const double speed_variance = config_.speed_noise * config_.speed_noise * seconds;
    const double freedom = 2.0 * fit.count() - 4.0;
    const double expected = variance + speed_variance * seconds * seconds / 60.0;
    if (fit.residual() / expected > freedom + 4.0 * std::sqrt(2.0 * freedom)) return std::nullopt;

    const Fix& last = chain.front();
    Gaussian<state_size> start;
    start.mean = state_from(fit, last, 0, config_.starts_backwards);

    // Errors of the mean position and of the factor are independent. This is what they do to the state.
    const Complex arm = fit.path_from_middle(last);
    const double sign = config_.starts_backwards ? -1.0 : 1.0;
    Matrix<state_size, 4> from_errors = Matrix<state_size, 4>::Zero();
    from_errors.block<2, 2>(0, 0).setIdentity();
    from_errors.block<2, 2>(0, 2) << arm.real(), -arm.imag(), arm.imag(), arm.real();
    from_errors(iheading, 2) = -factor.imag() / std::norm(factor);
    from_errors(iheading, 3) = factor.real() / std::norm(factor);
    from_errors(ispeed, 2) = sign * factor.real() / speed;
    from_errors(ispeed, 3) = sign * factor.imag() / speed;
    Vector<4> variances;
    variances << variance / fit.count(), variance / fit.count(), variance / fit.spread(), variance / fit.spread();
    start.covariance = from_errors * variances.asDiagonal() * from_errors.transpose();

    // The unknown gyro offset has bent the path; heading and offset errors therefore belong together.
    State slope = state_from(other_offset, last, 1, config_.starts_backwards) - start.mean;
    slope[iheading] = wrap_angle(slope[iheading]);
    slope /= offset_change;
    slope[ioffset] = 1.0;
    if (!config_.gyro_rate) slope = State::Unit(ioffset);
    start.covariance += config_.offset_sd * config_.offset_sd * slope * slope.transpose();

    // The speed and the unmeasured turning at the end differ from their averages over the way.
    const double turn = config_.gyro_rate ? config_.turn_noise : config_.free_turn_noise;
    start.covariance(ispeed, ispeed) += speed_variance / 3.0;
    start.covariance(iheading, iheading) += turn * turn * seconds / 3.0;
    start.covariance(ix, ix) += speed_variance * seconds * seconds / 100.0;
    start.covariance(iy, iy) += speed_variance * seconds * seconds / 100.0;
    make_symmetric<state_size>(start.covariance);
    return start;
}

std::vector<StartFinder::Match> StartFinder::matches_at(
    const Pose& pose, const std::vector<Detection>& detections,
    const std::vector<std::vector<Eigen::Vector2d>>& candidates) const {
    State state = State::Zero();
    state.head<3>() = pose;
    const double limit = chi_square_limit_2(0.999);
    const double range_reach = 2.0 * std::sqrt(limit) * config_.range_noise;
    std::vector<Match> matches;
    for (std::size_t d = 0; d < detections.size(); ++d) {
        double best = limit;
        const Eigen::Vector2d* nearest = nullptr;
        for (const Eigen::Vector2d& beacon : candidates[d]) {
            // Most beacons are at the wrong distance, and the distance is much cheaper than the direction.
            if (std::abs((beacon - pose.head<2>()).norm() - detections[d].range) > range_reach) continue;
            const Vector<2> view = view_of(state, beacon);
            const double range_error = (detections[d].range - view[0]) / config_.range_noise;
            const double bearing_error = wrap_angle(detections[d].bearing - view[1]) / config_.bearing_noise;
            // The trial pose comes from two noisy detections, so allow for about twice the noise.
            const double square = 0.25 * (range_error * range_error + bearing_error * bearing_error);
            const bool taken = std::any_of(matches.begin(), matches.end(),
                                           [&](const Match& match) { return match.beacon == beacon; });
            if (square < best && !taken) {
                best = square;
                nearest = &beacon;
            }
        }
        if (nearest != nullptr) matches.push_back({d, *nearest});
    }
    return matches;
}

std::optional<Gaussian<3>> StartFinder::refined(Pose pose, const std::vector<Detection>& detections,
                                                const std::vector<Match>& matches) const {
    // Gauss-Newton iteration for the pose that explains all matches best.
    Gaussian<3> result;
    for (int round = 0; round < 6; ++round) {
        State state = State::Zero();
        state.head<3>() = pose;
        Matrix<3> information = Matrix<3>::Zero();
        Vector<3> gradient = Vector<3>::Zero();
        for (const Match& match : matches) {
            const Vector<2> view = view_of(state, match.beacon);
            const Matrix<2, 3> h = view_jacobian(state, match.beacon).leftCols<3>();
            const Vector<2> error(detections[match.detection].range - view[0],
                                  wrap_angle(detections[match.detection].bearing - view[1]));
            const Vector<2> weight(1.0 / (config_.range_noise * config_.range_noise),
                                   1.0 / (config_.bearing_noise * config_.bearing_noise));
            information += h.transpose() * weight.asDiagonal() * h;
            gradient += h.transpose() * weight.asDiagonal() * error;
        }
        const Eigen::LLT<Matrix<3>> factor(information);
        if (factor.info() != Eigen::Success || !information.allFinite()) return std::nullopt;
        const Vector<3> change = factor.solve(gradient);
        pose += change;
        pose[2] = wrap_angle(pose[2]);
        result.covariance = factor.solve(Matrix<3>::Identity());
    }
    if (!pose.allFinite() || !result.covariance.allFinite()) return std::nullopt;
    result.mean = pose;
    return result;
}

std::optional<Gaussian<state_size>> StartFinder::from_scan(double time,
                                                           const std::vector<Detection>& all_detections) const {
    if (detections_are_many(all_detections)) return from_scan(time, thinned(all_detections));
    const std::vector<Fix> chain = fixes_.chain();
    const bool has_fix = chain.size() >= 2;
    const Eigen::Vector2d fix = has_fix ? chain.front().position : Eigen::Vector2d(0, 0);
    const double reach = has_fix ? 4.0 * config_.gps_noise + config_.max_speed * (time - chain.front().time) : 0.0;
    if (!config_.scan_has_identity && !has_fix) return std::nullopt;

    // Which beacons could each detection be?
    std::vector<Detection> detections;
    std::vector<std::vector<Eigen::Vector2d>> candidates;
    std::vector<Eigen::Vector2d> near;
    if (!config_.scan_has_identity) {
        for (const Eigen::Vector2d& beacon : config_.beacons) {
            if ((beacon - fix).norm() <= config_.scan_range + reach + 5.0 * config_.range_noise) near.push_back(beacon);
        }
        if (near.size() > most_candidates) return std::nullopt;  // too many for a complete search
    }
    for (const Detection& detection : all_detections) {
        if (!is_measurement(detection.range) || !is_measurement(detection.bearing) || detection.range <= 0.0) continue;
        if (config_.scan_has_identity) {
            if (detection.beacon < 1 || detection.beacon > config_.beacons.size()) continue;
            candidates.push_back({config_.beacons[detection.beacon - 1]});
        } else {
            candidates.push_back(near);
        }
        detections.push_back(detection);
    }
    // Two known beacons are enough if the fixes agree with the result; otherwise a third one has to.
    const std::size_t needed = config_.scan_has_identity && has_fix ? 2 : 3;
    if (detections.size() < needed) return std::nullopt;

    // Every pair of detections together with a pair of beacons fixes a pose. The one that explains most detections
    // wins, but only if no clearly different pose comes close.
    const auto seen_from_vehicle = [](const Detection& d) {
        return Eigen::Vector2d(d.range * std::cos(d.bearing), d.range * std::sin(d.bearing));
    };
    struct Trial {
        Pose pose;
        std::size_t matches;
    };
    std::vector<Trial> trials;
    const double tolerance = 4.0 * std::sqrt(2.0) * (config_.range_noise + config_.scan_range * config_.bearing_noise);
    if (tolerance > config_.scan_range) return std::nullopt;  // too noisy to show a direction
    for (std::size_t i = 0; i < detections.size(); ++i) {
        for (std::size_t j = i + 1; j < detections.size(); ++j) {
            const Eigen::Vector2d a = seen_from_vehicle(detections[i]);
            const Eigen::Vector2d b = seen_from_vehicle(detections[j]);
            if ((b - a).norm() < 2.0 * tolerance) continue;  // too close together to show a direction
            for (const Eigen::Vector2d& beacon_a : candidates[i]) {
                for (const Eigen::Vector2d& beacon_b : candidates[j]) {
                    const Eigen::Vector2d between = beacon_b - beacon_a;
                    if (std::abs(between.norm() - (b - a).norm()) > tolerance) continue;
                    Pose pose;
                    pose[2] = wrap_angle(std::atan2(between.y(), between.x()) - std::atan2(b.y() - a.y(), b.x() - a.x()));
                    const double c = std::cos(pose[2]);
                    const double s = std::sin(pose[2]);
                    pose[0] = beacon_a.x() - (c * a.x() - s * a.y());
                    pose[1] = beacon_a.y() - (s * a.x() + c * a.y());
                    if (has_fix && (pose.head<2>() - fix).norm() > reach + tolerance) continue;
                    if (trials.size() == most_trials) return std::nullopt;  // hopelessly ambiguous
                    trials.push_back({pose, 0});
                }
            }
        }
    }
    if (trials.empty()) return std::nullopt;
    for (Trial& trial : trials) trial.matches = matches_at(trial.pose, detections, candidates).size();
    const Trial best = *std::max_element(trials.begin(), trials.end(),
                                         [](const Trial& a, const Trial& b) { return a.matches < b.matches; });
    if (best.matches < needed || 2 * best.matches <= detections.size()) return std::nullopt;
    const std::optional<Gaussian<3>> pose = refined(best.pose, detections, matches_at(best.pose, detections, candidates));
    if (!pose) return std::nullopt;
    const std::vector<Match> matches = matches_at(pose->mean, detections, candidates);
    if (matches.size() < best.matches) return std::nullopt;
    for (const Trial& trial : trials) {
        const bool other = (trial.pose - pose->mean).head<2>().norm() > 2.0 * tolerance ||
                           std::abs(wrap_angle(trial.pose[2] - pose->mean[2])) > 0.3;
        if (other && trial.matches + 1 >= best.matches) return std::nullopt;
    }

    Gaussian<state_size> start;
    start.mean << pose->mean, 0.0, 0.0;
    start.covariance.setZero();
    start.covariance.block<3, 3>(0, 0) = 2.0 * pose->covariance;  // careful, because a match may be wrong
    const double speed_sd = 0.5 * config_.max_speed;
    start.covariance(ispeed, ispeed) = speed_sd * speed_sd;
    start.covariance(ioffset, ioffset) = config_.offset_sd * config_.offset_sd;
    make_symmetric<state_size>(start.covariance);
    return start;
}

}  // namespace kfs
