#pragma once

#include "fix_watch.hpp"
#include "motion_model.hpp"
#include "start_finder.hpp"

namespace kfs {

/// What the extended and the unscented filter have in common: start, prediction in time, test of every measurement,
/// assignment of beacons, way out of a lock-out. They only differ in how they approximate the nonlinear functions.
class PoseFilter : public Filter {
public:
    explicit PoseFilter(const FilterConfig& config);

    Judgement gyro(double time, double rate) override;
    Judgement gps(double time, Eigen::Vector2d position) override;
    std::vector<Judgement> scan(double time, const std::vector<Detection>& detections) override;
    void advance(double time) override;
    std::optional<Estimate> estimate() const override;
    double nees(const Truth& truth) const override;
    int components() const override { return config_.gyro_rate ? 5 : 4; }
    int restarts() const override { return restarts_; }
    double conditioning() const override;

protected:
    /// Mean and covariance after the motion, without process noise.
    virtual Gaussian<state_size> predicted(const Gaussian<state_size>& state, TurnInput turn, double seconds) const = 0;

    /// The view of a beacon around the current estimate. `noise` already contains the sensor noise and may be raised
    /// by the error of the approximation.
    virtual Linearised<state_size, 2> linearised(const Gaussian<state_size>& state, const Eigen::Vector2d& beacon,
                                                 const Vector<2>& view, const Matrix<2>& noise) const = 0;

private:
    struct Candidate {
        std::size_t detection;
        std::size_t beacon;
        double nis;
    };

    bool gyro_is_silent(double time) const;
    void predict(double seconds, TurnInput turn);
    Judgement judge_known(const Detection& detection);
    void assign_beacons(const std::vector<Detection>& detections, std::vector<Judgement>& judgements);
    bool too_close(const Eigen::Vector2d& beacon) const;
    KalmanUpdate<state_size, 2> compare(const Detection& detection, const Eigen::Vector2d& beacon) const;
    void start_over(std::size_t fixes_to_keep);

    FilterConfig config_;
    double gate_limit_;
    Matrix<2> scan_noise_;
    std::optional<Gaussian<state_size>> state_;
    StartFinder finder_;
    FixWatch watch_;
    std::size_t scan_used_ = 0;  // detections since the last accepted fix
    std::size_t scan_refused_ = 0;
    int useless_scans_ = 0;
    double time_ = 0.0;
    double last_rate_ = 0.0;
    double last_gyro_time_ = 0.0;
    double turned_since_gyro_ = 0.0;
    int restarts_ = 0;
};

class ExtendedFilter final : public PoseFilter {
public:
    using PoseFilter::PoseFilter;

protected:
    Gaussian<state_size> predicted(const Gaussian<state_size>& state, TurnInput turn, double seconds) const override;
    Linearised<state_size, 2> linearised(const Gaussian<state_size>& state, const Eigen::Vector2d& beacon,
                                         const Vector<2>& view, const Matrix<2>& noise) const override;
};

class UnscentedFilter final : public PoseFilter {
public:
    using PoseFilter::PoseFilter;

protected:
    Gaussian<state_size> predicted(const Gaussian<state_size>& state, TurnInput turn, double seconds) const override;
    Linearised<state_size, 2> linearised(const Gaussian<state_size>& state, const Eigen::Vector2d& beacon,
                                         const Vector<2>& view, const Matrix<2>& noise) const override;
};

}  // namespace kfs
