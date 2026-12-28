#pragma once

#include <Eigen/Eigenvalues>

#include "gaussian.hpp"

namespace kfs {

/// How far a covariance matrix is from losing its positive definiteness: 1 for independent components, 0 at the limit.
/// Works on the correlation matrix, because metres and radians per second cannot be compared.
template <int N>
double smallest_correlation_eigenvalue(const Matrix<N>& covariance) {
    const Vector<N> scale = covariance.diagonal().cwiseSqrt().cwiseInverse();
    const Matrix<N> correlation = scale.asDiagonal() * covariance * scale.asDiagonal();
    return Eigen::SelfAdjointEigenSolver<Matrix<N>>(correlation, Eigen::EigenvaluesOnly).eigenvalues()[0];
}

}  // namespace kfs
