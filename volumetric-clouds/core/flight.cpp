#include "flight.hpp"

#include "sky.hpp"

namespace nimbus {
namespace {

// Numbers with few digits are easier to read in the panel and in presets.
double rounded(double value) { return std::round(value * 1e4) / 1e4 + 0.0; }

}  // namespace

void Flight::releaseAll() {
    held_.fill(false);
    hurries_ = false;
}

bool Flight::isMoving() const {
    return std::any_of(held_.begin(), held_.end(), [](bool h) { return h; });
}

void Flight::changeSpeed(double steps) { speed_ = std::clamp(speed_ * std::pow(1.25, steps), 0.05, 20.0); }

void Flight::step(Settings& settings, double seconds) {
    const auto pull = [&](Way plus, Way minus) { return (held_[static_cast<std::size_t>(plus)] ? 1.0 : 0.0) - (held_[static_cast<std::size_t>(minus)] ? 1.0 : 0.0); };
    const double yaw = settings[Id::CameraYaw];
    const Vec3 forward = directionOf(settings[Id::CameraPitch], yaw);
    const Vec3 right = directionOf(0, yaw - 90);
    const Vec3 way = forward * pull(Way::Forwards, Way::Backwards) + right * pull(Way::Right, Way::Left) + Vec3{0, 1, 0} * pull(Way::Up, Way::Down);
    const double size = length(way);
    if (size < 1e-6) return;
    const Vec3 move = way * (std::clamp(seconds, 0.0, longestStep) * speed_ * (hurries_ ? 2 : 1) / size) + rest_;
    int axis = 0;
    for (const Id id : {Id::CameraX, Id::CameraY, Id::CameraZ}) {
        const double wanted = settings[id] + move[axis];
        settings.set(id, rounded(wanted));
        rest_[axis] = wanted - rounded(wanted);
        ++axis;
    }
}

void Flight::turn(Settings& settings, double right, double down) {
    const double yaw = settings[Id::CameraYaw] - right * degreesPerPixel;
    settings.set(Id::CameraYaw, rounded(yaw - 360 * std::floor(yaw / 360)));
    settings.set(Id::CameraPitch, rounded(settings[Id::CameraPitch] - down * degreesPerPixel));
}

void moveSun(Settings& settings, double degrees) {
    // The sky turns around an axis that points to the pole, as in the middle latitudes.
    const Vec3 pole = directionOf(40, 0);
    const Vec3 sun = directionOf(settings[Id::SunElevation], settings[Id::SunAzimuth]);
    const double angle = radians(degrees);
    const Vec3 moved = sun * std::cos(angle) + cross(pole, sun) * -std::sin(angle) + pole * (dot(pole, sun) * (1 - std::cos(angle)));
    const double azimuth = std::atan2(moved.x, moved.z) * 180 / pi;
    settings.set(Id::SunElevation, rounded(std::asin(std::clamp(moved.y, -1.0, 1.0)) * 180 / pi));
    settings.set(Id::SunAzimuth, rounded(azimuth < 0 ? azimuth + 360 : azimuth));
}

}  // namespace nimbus
