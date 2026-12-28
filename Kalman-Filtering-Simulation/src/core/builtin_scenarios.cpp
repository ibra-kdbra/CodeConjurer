#include "kfs/scenario.hpp"

namespace kfs {
namespace {

const std::string straight_drive = R"([vehicle]
start = 0 0 35 6            # x, y, heading in degrees, speed

[course]
hold 130 6
)";

const std::string far_drive = R"([vehicle]
start = 2600 -1400 155 9    # far from the origin, heading away from it

[course]
hold 130 9
)";

const std::string turning_drive = R"([vehicle]
start = -60 -40 0 5

[course]                    # ten corners, always at the same speed
goto 30 -45 5
goto 55 20 5
goto 10 5 5
goto -15 70 5
goto -80 60 5
goto -50 10 5
goto -110 -20 5
goto -70 -80 5
goto 20 -90 5
goto 90 -70 5
hold 120 5
)";

const std::string changing_drive = R"([vehicle]
start = 40 60 -90 0         # standing still

[course]
stop 3
goto 45 10 7
goto 0 -20 3
goto -50 -10 8
stop 4
goto -90 30 5
goto -60 75 2.5
goto -5 85 9
goto 50 110 4
stop 2
goto 90 60 7
goto 60 0 5
hold 60 6
)";

const std::string plain_sensors = R"(
[gps]
rate_hz = 1
noise_m = 3

[gyro]
rate_hz = 10
noise_deg_s = 0.06
offset_deg_s = 0.4
)";

std::string scanner(const std::string& area) {
    return R"(
[beacons]
rate_hz = 5
range_m = 1 90
range_noise_m = 1.5
bearing_noise_deg = 1.2
random = )" + area + "\n";
}

std::string head(const std::string& name, int seconds) {
    return "[scenario]\nname = " + name + "\nduration_s = " + std::to_string(seconds) + "\nstep_s = 0.1\n\n";
}

std::string hard_drive(const std::string& name, const std::string& identity) {
    return head(name, 420) + R"([vehicle]
start = -150 -100 45 0

[gps]
rate_hz = 1
noise_m = 3
fault_probability = 0.05    # one fix in twenty is wrong
fault_kind = jump
fault_size_m = 120
outage = 60 80 70           # no fix inside this circle: x, y, radius
outage = -40 -150 45

[gyro]
rate_hz = 10
noise_deg_s = 0.06
offset_deg_s = -2.5
offset_walk_deg_s = 0.01

[beacons]
rate_hz = 10
range_m = 1 80
range_noise_m = 1
bearing_noise_deg = 1.15
miss_probability = 0.1
false_detections = 0.1      # on average, per scan
identity = )" + identity + R"(
random = 150 260            # number, half width of the square

[course]
stop 4
goto -90 -30 6
goto -20 20 8
goto 60 40 6
goto 120 110 7
goto 60 150 4
stop 3
goto 95 125 -2              # back out of a dead end
goto 100 90 -3
goto 40 95 5
goto -30 140 8
goto -120 120 6
goto -100 50 3
goto -160 10 7
turn 180 4
turn 0 4
goto -80 -60 9
goto -40 -140 6
goto -95 -170 -2.5
goto -60 -120 4
goto 40 -170 8
goto 130 -120 7
goto 170 -20 9
goto 90 -10 5
goto 60 80 6
goto -10 60 4
stop 5
goto -90 0 7
goto -170 -60 8
hold 60 5
)";
}

std::vector<BuiltinScenario> make_all() {
    return {
        {"straight", head("straight line from the origin", 120) + straight_drive + plain_sensors},
        {"far-start", head("straight line far from the origin", 120) + far_drive + plain_sensors},
        {"turns", head("sharp turns at constant speed", 150) + turning_drive + plain_sensors},
        {"stop-and-go", head("sharp turns with changing speed", 150) + changing_drive + plain_sensors},
        {"straight-beacons",
         head("straight line from the origin, with beacons", 120) + straight_drive + plain_sensors +
             scanner("120 330 300 210")},
        {"far-start-beacons",
         head("straight line far from the origin, with beacons", 120) + far_drive + plain_sensors +
             scanner("240 520 2110 -1170")},
        {"turns-beacons",
         head("sharp turns at constant speed, with beacons", 150) + turning_drive + plain_sensors + scanner("40 170")},
        {"stop-and-go-beacons",
         head("sharp turns with changing speed, with beacons", 150) + changing_drive + plain_sensors +
             scanner("40 170")},
        {"hard", hard_drive("long course with every difficulty", "yes")},
        {"hard-anonymous", hard_drive("the long course with unidentified beacons", "no")},
    };
}

}  // namespace

const std::vector<BuiltinScenario>& builtin_scenarios() {
    static const std::vector<BuiltinScenario> all = make_all();
    return all;
}

}  // namespace kfs
