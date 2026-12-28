#pragma once

#include <Eigen/Cholesky>
#include <Eigen/Core>
#include <array>
#include <cmath>
#include <functional>

#include "kfs/filter.hpp"

namespace kfs {

template <int N>
using Vector = Eigen::Matrix<double, N, 1>;
template <int Rows, int Columns = Rows>
using Matrix = Eigen::Matrix<double, Rows, Columns>;

/// False for infinity, NaN and absurdly large numbers.
inline bool is_measurement(double value) { return std::abs(value) <= largest_measurement; }

/// A normally distributed estimate.
template <int N>
struct Gaussian {
    Vector<N> mean = Vector<N>::Zero();
    Matrix<N> covariance = Matrix<N>::Identity();
};

template <int N>
Eigen::LLT<Matrix<N>> cholesky(const Matrix<N>& matrix, const char* what) {
    Eigen::LLT<Matrix<N>> factor(matrix);
    // LLT does not notice NaN.
    if (factor.info() != Eigen::Success || !matrix.allFinite()) {
        throw FilterError(std::string(what) + " is not positive definite");
    }
    return factor;
}

template <int N>
void make_symmetric(Matrix<N>& matrix) {
    matrix = (0.5 * (matrix + matrix.transpose())).eval();
}

template <int N>
double normalised_square(const Vector<N>& error, const Matrix<N>& covariance, const char* what) {
    return cholesky<N>(covariance, what).matrixL().solve(error).squaredNorm();
}

/// A measurement written as a linear function of the state error: innovation = jacobian * error + noise.
template <int N, int M>
struct Linearised {
    Vector<M> innovation;
    Matrix<M, N> jacobian;
    Matrix<M> noise;
};

/// The measurement update of the Kalman filter (Bar-Shalom et al., section 5.2). The innovation test needs only the
/// constructor; apply() changes the estimate.
template <int N, int M>
class KalmanUpdate {
public:
    KalmanUpdate(const Gaussian<N>& prior, const Linearised<N, M>& measurement)
        : measurement_(measurement),
          cross_(prior.covariance * measurement.jacobian.transpose()),
          innovation_covariance_(measurement.jacobian * cross_ + measurement.noise) {
        make_symmetric<M>(innovation_covariance_);
        factor_ = cholesky<M>(innovation_covariance_, "the innovation covariance");
        nis_ = nis_of(measurement.innovation);
    }

    double nis() const { return nis_; }

    /// The same for another measurement of the same thing.
    double nis_of(const Vector<M>& innovation) const { return factor_.matrixL().solve(innovation).squaredNorm(); }

    const Vector<M>& innovation() const { return measurement_.innovation; }

    /// Logarithm of the determinant of the innovation covariance.
    double log_determinant() const {
        return 2.0 * factor_.matrixLLT().diagonal().array().log().sum();
    }

    void apply(Gaussian<N>& state) const {
        const Matrix<N, M> gain = factor_.solve(cross_.transpose()).transpose();
        state.mean += gain * measurement_.innovation;
        // Joseph form: a sum of two squares, which stays positive definite where (I - KH) P loses it to rounding.
        const Matrix<N> rest = Matrix<N>::Identity() - gain * measurement_.jacobian;
        state.covariance =
            (rest * state.covariance * rest.transpose() + gain * measurement_.noise * gain.transpose()).eval();
        make_symmetric<N>(state.covariance);
    }

private:
    Linearised<N, M> measurement_;
    Matrix<N, M> cross_;
    Matrix<M> innovation_covariance_;
    Eigen::LLT<Matrix<M>> factor_;
    double nis_ = 0.0;
};

/// Sigma points of the scaled unscented transformation (Julier, Uhlmann 2004; Wan, van der Merwe 2000) with alpha = 1,
/// beta = 2, kappa = 0. All weights are then zero or positive, so every covariance computed from them stays positive
/// definite; other common choices give the centre a negative weight.
template <int N>
struct SigmaPoints {
    static constexpr int count = 2 * N + 1;
    static constexpr double mean_weight(int i) { return i == 0 ? 0.0 : 0.5 / N; }
    static constexpr double covariance_weight(int i) { return i == 0 ? 2.0 : 0.5 / N; }

    explicit SigmaPoints(const Gaussian<N>& state) {
        const Matrix<N> root = cholesky<N>(state.covariance, "the state covariance").matrixL();
        const double spread = std::sqrt(static_cast<double>(N));
        points[0] = state.mean;
        for (int i = 0; i < N; ++i) {
            points[static_cast<std::size_t>(1 + i)] = state.mean + spread * root.col(i);
            points[static_cast<std::size_t>(1 + N + i)] = state.mean - spread * root.col(i);
        }
    }

    std::array<Vector<N>, static_cast<std::size_t>(count)> points;
};

/// Weighted mean of vectors in which component `angle` is a direction (-1 for none). Directions are averaged as unit
/// vectors, because the plain average of +179 and -179 degrees would point the opposite way.
template <int M, std::size_t Count, class Weight>
Vector<M> weighted_mean(const std::array<Vector<M>, Count>& values, Weight weight, int angle) {
    Vector<M> mean = Vector<M>::Zero();
    double cosine = 0.0;
    double sine = 0.0;
    for (std::size_t i = 0; i < Count; ++i) {
        const double w = weight(static_cast<int>(i));
        mean += w * values[i];
        if (angle >= 0) {
            cosine += w * std::cos(values[i][angle]);
            sine += w * std::sin(values[i][angle]);
        }
    }
    if (angle >= 0) mean[angle] = std::atan2(sine, cosine);
    return mean;
}

}  // namespace kfs
