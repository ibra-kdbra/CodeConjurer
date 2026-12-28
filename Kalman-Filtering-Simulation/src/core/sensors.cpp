#include "sensors.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "kfs/angle.hpp"

namespace kfs {

double Sensors::Clock::time() const { return rate > 0.0 ? sample / rate : std::numeric_limits<double>::infinity(); }

Sensors::Sensors(const Scenario& scenario, std::uint64_t seed)
    : gps_(scenario.gps),
      gyro_(scenario.gyro),
      scanner_(scenario.beacons),
      gps_noise_(seed, Stream::gps_noise),
      gps_faults_(seed, Stream::gps_faults),
      gyro_noise_(seed, Stream::gyro),
      scan_noise_(seed, Stream::scanner) {
    if (gps_) gps_clock_.rate = gps_->rate_hz;
    if (gyro_) {
        gyro_clock_.rate = gyro_->rate_hz;
        gyro_clock_.sample = 1.0;  // a sample is the mean since the previous one, so the first comes after one interval
        offset_ = to_radians(gyro_->offset_deg_s);
    }
    if (scanner_) {
        scan_clock_.rate = scanner_->rate_hz;
        beacons_ = scanner_->fixed;
        Random map(seed, Stream::beacon_map);
        for (std::size_t i = 0; i < scanner_->random_count; ++i) {
            Beacon beacon;
            beacon.x = scanner_->random_centre.x + map.between(-1.0, 1.0) * scanner_->random_half_width_m;
            beacon.y = scanner_->random_centre.y + map.between(-1.0, 1.0) * scanner_->random_half_width_m;
            beacons_.push_back(beacon);
        }
    }
}

double Sensors::next_time() const { return std::min({gyro_clock_.time(), gps_clock_.time(), scan_clock_.time()}); }

std::optional<Sample> Sensors::take(const VehicleState& truth) {
    const double time = next_time();
    if (gyro_clock_.time() == time) {
        ++gyro_clock_.sample;
        return take_gyro(truth);
    }
    if (gps_clock_.time() == time) {
        ++gps_clock_.sample;
        return take_gps(truth);
    }
    ++scan_clock_.sample;
    return take_scan(truth);
}

Sample Sensors::take_gyro(const VehicleState& truth) {
    const double interval = 1.0 / gyro_->rate_hz;
    const double mean_rate = (truth.turned - turned_before_) / interval;
    turned_before_ = truth.turned;
    offset_ += to_radians(gyro_->offset_walk_deg_s) * std::sqrt(interval) * gyro_noise_.normal();
    return GyroSample{mean_rate + offset_ + to_radians(gyro_->noise_deg_s) * gyro_noise_.normal()};
}

std::optional<Sample> Sensors::take_gps(const VehicleState& truth) {
    // Always the same number of draws, so that a fault or an outage does not shift the noise of later fixes.
    GpsSample fix;
    fix.x = truth.x + gps_->noise_m * gps_noise_.normal();
    fix.y = truth.y + gps_->noise_m * gps_noise_.normal();
    fix.faulty = gps_faults_.chance(gps_->fault_probability);
    const double direction = gps_faults_.between(-pi, pi);
    for (const Circle& outage : gps_->outages) {
        if (std::hypot(truth.x - outage.x, truth.y - outage.y) >= outage.radius) continue;
        if (gps_->outage_is_silent) return std::nullopt;
        fix.faulty = true;
    }
    if (fix.faulty) {
        switch (gps_->fault_kind) {
            case FaultKind::jump:
                fix.x += gps_->fault_size_m * std::cos(direction);
                fix.y += gps_->fault_size_m * std::sin(direction);
                break;
            case FaultKind::origin: fix.x = fix.y = 0.0; break;
            case FaultKind::stuck:
                if (!last_fix_) return std::nullopt;  // nothing to repeat
                fix.x = last_fix_->x;
                fix.y = last_fix_->y;
                break;
        }
    }
    last_fix_ = fix;
    return fix;
}

Sample Sensors::take_scan(const VehicleState& truth) {
    struct Echo {
        Detection detection;
        std::size_t true_beacon;
    };
    const double half_view = 0.5 * to_radians(scanner_->field_of_view_deg);
    std::vector<Echo> echoes;
    for (std::size_t i = 0; i < beacons_.size(); ++i) {
        const double dx = beacons_[i].x - truth.x;
        const double dy = beacons_[i].y - truth.y;
        const double range = std::hypot(dx, dy);
        const double bearing = wrap_angle(std::atan2(dy, dx) - truth.heading);
        if (range < scanner_->min_range_m || range > scanner_->max_range_m || std::abs(bearing) > half_view) continue;
        if (scan_noise_.chance(scanner_->miss_probability)) continue;
        Echo echo;
        echo.detection.range = range + scanner_->range_noise_m * scan_noise_.normal();
        echo.detection.bearing = wrap_angle(bearing + to_radians(scanner_->bearing_noise_deg) * scan_noise_.normal());
        echo.detection.beacon = i + 1;
        echo.true_beacon = i + 1;
        // A distance cannot be negative. Folding it to its positive value would make near beacons look too far away.
        if (echo.detection.range > 0.0) echoes.push_back(echo);
    }
    for (int left = scan_noise_.poisson(scanner_->false_detections); left > 0; --left) {
        Echo echo;
        echo.detection.range = scan_noise_.between(scanner_->min_range_m, scanner_->max_range_m);
        echo.detection.bearing = wrap_angle(scan_noise_.between(-half_view, half_view));
        // Half of the false echoes carry the number of a real beacon, the others one that does not exist.
        echo.detection.beacon = 1 + scan_noise_.below(2 * std::max<std::size_t>(beacons_.size(), 1));
        echo.true_beacon = 0;
        if (echo.detection.range > 0.0) echoes.push_back(echo);
    }
    // From right to left, as a turning scanner sees them, so that the order gives no hint about the identity.
    std::sort(echoes.begin(), echoes.end(),
              [](const Echo& a, const Echo& b) { return a.detection.bearing < b.detection.bearing; });
    ScanSample scan;
    for (Echo& echo : echoes) {
        if (!scanner_->identity) echo.detection.beacon = 0;
        scan.detections.push_back(echo.detection);
        scan.true_beacons.push_back(echo.true_beacon);
    }
    return scan;
}

}  // namespace kfs
