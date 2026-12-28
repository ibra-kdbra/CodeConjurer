#include "kfs/filter.hpp"

#include <algorithm>
#include <cmath>

#include "linear_filter.hpp"
#include "pose_filter.hpp"

namespace kfs {

const char* name_of(FilterKind kind) {
    switch (kind) {
        case FilterKind::linear: return "lkf";
        case FilterKind::extended: return "ekf";
        case FilterKind::unscented: return "ukf";
    }
    return "unknown";
}

std::optional<FilterKind> filter_from_name(std::string_view name) {
    for (const FilterKind kind : all_filters) {
        if (name == name_of(kind)) return kind;
    }
    return std::nullopt;
}

const char* name_of(Verdict verdict) {
    switch (verdict) {
        case Verdict::used: return "used";
        case Verdict::starting: return "starting";
        case Verdict::rejected: return "rejected";
        case Verdict::unassigned: return "unassigned";
        case Verdict::unknown: return "unknown";
        case Verdict::too_close: return "too_close";
        case Verdict::ignored: return "ignored";
        case Verdict::invalid: return "invalid";
    }
    return "unknown";
}

double chi_square_limit_2(double probability) { return -2.0 * std::log1p(-probability); }

std::unique_ptr<Filter> make_filter(FilterKind kind, const FilterConfig& given) {
    FilterConfig config = given;
    // A perfect sensor would make the innovation covariance singular once the filter is sure of itself.
    config.gps_noise = std::max(given.gps_noise, 1e-3);
    config.gyro_noise = std::max(given.gyro_noise, 1e-6);
    config.range_noise = std::max(given.range_noise, 1e-3);
    config.bearing_noise = std::max(given.bearing_noise, 1e-5);
    switch (kind) {
        case FilterKind::linear: return std::make_unique<LinearFilter>(config);
        case FilterKind::unscented: return std::make_unique<UnscentedFilter>(config);
        case FilterKind::extended: break;
    }
    return std::make_unique<ExtendedFilter>(config);
}

}  // namespace kfs
