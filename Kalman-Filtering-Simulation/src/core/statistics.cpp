#include "kfs/statistics.hpp"

#include <algorithm>
#include <cmath>

#include "gaussian.hpp"
#include "kfs/angle.hpp"

namespace kfs {

std::optional<double> Mean::root() const {
    const std::optional<double> mean = value();
    return mean ? std::optional<double>(std::sqrt(*mean)) : std::nullopt;
}

void SensorCounts::add(const Judgement& judgement, bool is_faulty) {
    ++taken;
    faulty += is_faulty ? 1 : 0;
    switch (judgement.verdict) {
        case Verdict::used:
            ++used;
            faulty_used += is_faulty ? 1 : 0;
            if (judgement.nis) nis.add(*judgement.nis);
            break;
        case Verdict::starting: ++starting; break;
        case Verdict::rejected: ++rejected; break;
        case Verdict::unassigned: ++unassigned; break;
        case Verdict::unknown: ++unknown; break;
        case Verdict::too_close: ++too_close; break;
        case Verdict::ignored:
        case Verdict::invalid: ++ignored; break;
    }
}

std::optional<double> Statistics::position_rmse() const {
    if (steps_with_estimate == 0) return std::nullopt;
    return std::sqrt(*square_x.value() + *square_y.value());
}

void Statistics::add(const Estimate& estimate, const Truth& truth, double state_nees) {
    ++steps_with_estimate;
    const Vector<2> error(estimate.x - truth.x, estimate.y - truth.y);
    square_x.add(error[0] * error[0]);
    square_y.add(error[1] * error[1]);
    largest_position_error = std::max(largest_position_error, error.norm());
    if (estimate.heading) {
        const double wrong = wrap_angle(*estimate.heading - truth.heading);
        square_heading.add(wrong * wrong);
    }
    square_speed.add((estimate.speed - truth.speed) * (estimate.speed - truth.speed));
    nees.add(state_nees);
    position_nees.add(normalised_square<2>(error, estimate.position_covariance, "the position covariance"));
    if (estimate.gyro_offset) final_offset_error = *estimate.gyro_offset - truth.gyro_offset;
}

double chi_square_quantile(double freedom, double normal_quantile) {
    const double part = 2.0 / (9.0 * freedom);
    const double root = 1.0 - part + normal_quantile * std::sqrt(part);
    return freedom * root * root * root;
}

}  // namespace kfs
