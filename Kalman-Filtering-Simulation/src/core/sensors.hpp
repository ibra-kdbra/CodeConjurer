#pragma once

#include <cstddef>
#include <optional>
#include <variant>
#include <vector>

#include "kfs/filter.hpp"
#include "kfs/random.hpp"
#include "kfs/scenario.hpp"
#include "kfs/vehicle.hpp"

namespace kfs {

struct GyroSample {
    double rate = 0.0;  // rad/s
};
struct GpsSample {
    double x = 0.0;
    double y = 0.0;
    bool faulty = false;
};
struct ScanSample {
    std::vector<Detection> detections;
    std::vector<std::size_t> true_beacons;  // for each detection, 0 for a false one
};
using Sample = std::variant<GyroSample, GpsSample, ScanSample>;

/// All sensors of a scenario. Sample k of a sensor belongs to the time k / rate, which is exact for any run length.
class Sensors {
public:
    Sensors(const Scenario& scenario, std::uint64_t seed);

    /// Time of the next sample of any sensor; infinite if there is none.
    double next_time() const;

    /// Takes the sample that is due at next_time(). `truth` is the vehicle at that time. If several sensors are due at
    /// once, the gyro comes first, then GPS, then the scanner. Nothing if the sensor stays silent.
    std::optional<Sample> take(const VehicleState& truth);

    const std::vector<Beacon>& beacons() const { return beacons_; }
    double gyro_offset() const { return offset_; }  // rad/s, at the last sample

private:
    struct Clock {
        double rate = 0.0;
        double sample = 0.0;  // number of the next sample
        double time() const;
    };

    std::optional<Sample> take_gps(const VehicleState& truth);
    Sample take_gyro(const VehicleState& truth);
    Sample take_scan(const VehicleState& truth);

    std::optional<GpsSettings> gps_;
    std::optional<GyroSettings> gyro_;
    std::optional<BeaconSettings> scanner_;
    std::vector<Beacon> beacons_;
    Clock gps_clock_, gyro_clock_, scan_clock_;
    Random gps_noise_, gps_faults_, gyro_noise_, scan_noise_;
    double offset_ = 0.0;
    double turned_before_ = 0.0;
    std::optional<GpsSample> last_fix_;
};

}  // namespace kfs
