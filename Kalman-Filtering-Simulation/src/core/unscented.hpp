#pragma once

#include "gaussian.hpp"
#include "kfs/angle.hpp"

namespace kfs {

template <int N, int M>
struct Transformed {
    Gaussian<M> result;
    Matrix<N, M> cross;  ///< covariance between the argument and the result
};

/// Mean and covariance of function(x) for a normally distributed x. Component `angle` of the result is a direction
/// (-1 for none); all differences of directions are wrapped. No component of x itself is treated in a special way,
/// because the sigma points lie around the mean without wrapping.
template <int N, int M, class Function>
Transformed<N, M> unscented_transform(const Gaussian<N>& x, Function&& function, int angle) {
    using Points = SigmaPoints<N>;
    const Points sigma(x);
    std::array<Vector<M>, static_cast<std::size_t>(Points::count)> values;
    for (std::size_t i = 0; i < values.size(); ++i) values[i] = function(sigma.points[i]);

    Transformed<N, M> out;
    out.result.mean = weighted_mean<M>(values, &Points::mean_weight, angle);
    out.result.covariance.setZero();
    out.cross.setZero();
    for (std::size_t i = 0; i < values.size(); ++i) {
        Vector<M> difference = values[i] - out.result.mean;
        if (angle >= 0) difference[angle] = wrap_angle(difference[angle]);
        const double weight = Points::covariance_weight(static_cast<int>(i));
        out.result.covariance += weight * difference * difference.transpose();
        out.cross += weight * (sigma.points[i] - x.mean) * difference.transpose();
    }
    make_symmetric<M>(out.result.covariance);
    return out;
}

/// Writes a nonlinear measurement as the linear function that fits the sigma points best (statistical linearisation,
/// Simon, section 14.4). The part that no linear function explains is added to the noise. The Kalman update with the
/// result is algebraically the same as the usual P - K S K' of the unscented filter, but can use the Joseph form.
template <int N, int M, class Function>
Linearised<N, M> unscented_linearisation(const Gaussian<N>& x, Function&& function, int angle,
                                         const Vector<M>& measured, const Matrix<M>& noise) {
    const Transformed<N, M> view = unscented_transform<N, M>(x, function, angle);
    Linearised<N, M> out;
    out.innovation = measured - view.result.mean;
    if (angle >= 0) out.innovation[angle] = wrap_angle(out.innovation[angle]);
    out.jacobian = cholesky<N>(x.covariance, "the state covariance").solve(view.cross).transpose();
    out.noise = noise + view.result.covariance - out.jacobian * x.covariance * out.jacobian.transpose();
    make_symmetric<M>(out.noise);
    return out;
}

}  // namespace kfs
