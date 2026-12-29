#include "kit/camera.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <sstream>

namespace kit {
namespace {

constexpr float kSteepest = 89;
constexpr float kTurnSpeed = 70;  // degrees per second
constexpr float kFast = 5;

}  // namespace

void Camera::look(const View& view) {
  const glm::vec3 way = view.target - view.eye;
  distance_ = std::max(glm::length(way), 1e-3f);
  const glm::vec3 direction = way / distance_;
  eye_ = view.eye;
  pitch_ = std::clamp(glm::degrees(std::asin(std::clamp(direction.y, -1.0f, 1.0f))), -kSteepest, kSteepest);
  yaw_ = glm::degrees(std::atan2(direction.x, -direction.z));
}

glm::vec3 Camera::forward() const {
  const float yaw = glm::radians(yaw_), pitch = glm::radians(pitch_);
  return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
}

glm::vec3 Camera::right() const {
  const float yaw = glm::radians(yaw_);
  return {std::cos(yaw), 0, std::sin(yaw)};
}

void Camera::turn(float yawDegrees, float pitchDegrees) {
  const glm::vec3 target = eye_ + forward() * distance_;
  yaw_ = std::remainder(yaw_ + yawDegrees, 360.0f);
  pitch_ = std::clamp(pitch_ + pitchDegrees, -kSteepest, kSteepest);
  if (kind == Kind::Orbit) eye_ = target - forward() * distance_;
}

void Camera::move(const glm::vec3& step) {
  const glm::vec3 ahead = level ? glm::cross(glm::vec3(0, 1, 0), right()) : forward();
  eye_ += right() * step.x + glm::vec3(0, step.y, 0) + ahead * step.z;
}

void Camera::zoom(float steps) {
  if (kind == Kind::Orbit) {
    const glm::vec3 target = eye_ + forward() * distance_;
    distance_ = std::clamp(distance_ * std::pow(0.9f, steps), leastDistance, mostDistance);
    eye_ = target - forward() * distance_;
  } else {
    move({0, 0, steps * speed * 0.2f});
  }
}

void Camera::place(const glm::vec3& eye) { eye_ = eye; }

glm::mat4 Camera::viewFromWorld() const { return glm::lookAt(eye_, eye_ + forward(), glm::vec3(0, 1, 0)); }

glm::mat4 Camera::clipFromView(float aspect) const {
  // In a picture that is higher than wide the angle belongs to the width, so nothing is cut off.
  float half = std::tan(glm::radians(fieldOfView) / 2);
  if (aspect < 1) half /= aspect;
  return glm::perspective(2 * std::atan(half), aspect, nearPlane, farPlane);
}

bool CameraKeys::knows(Key key, Camera::Kind kind) {
  switch (key) {
    case 'W': case 'A': case 'S': case 'D': case PageUp: case PageDown: case Shift:
      return kind == Camera::Kind::Free;
    case 'I': case 'J': case 'K': case 'L': case Left: case Right: case Up: case Down:
      return kind != Camera::Kind::Own;
    default:
      return false;
  }
}

void CameraKeys::step(Camera& camera, double seconds) const {
  auto axis = [this](std::initializer_list<Key> plus, std::initializer_list<Key> minus) {
    auto any = [this](std::initializer_list<Key> keys) {
      return std::any_of(keys.begin(), keys.end(), [this](Key key) { return held_.count(key) > 0; });
    };
    return float(any(plus)) - float(any(minus));
  };
  // An orbiting camera moves to the side of the key, a free one turns to it.
  const float side = camera.kind == Camera::Kind::Orbit ? -1.0f : 1.0f;
  const float yaw = side * axis({'L', Right}, {'J', Left}), pitch = side * axis({'I', Up}, {'K', Down});
  if (yaw != 0 || pitch != 0) camera.turn(yaw * kTurnSpeed * float(seconds), pitch * kTurnSpeed * float(seconds));

  const glm::vec3 wish(axis({'D'}, {'A'}), axis({PageUp}, {PageDown}), axis({'W'}, {'S'}));
  if (camera.kind == Camera::Kind::Free && wish != glm::vec3(0))
    camera.move(glm::normalize(wish) * camera.speed * (held_.count(Shift) ? kFast : 1.0f) * float(seconds));
}

std::string CameraKeys::list(Camera::Kind kind, const Controls& taken) {
  std::ostringstream out;
  auto line = [&](std::initializer_list<Key> keys, const std::string& text) {
    std::string names;
    for (const Key key : keys)
      if (knows(key, kind) && !taken.knows(key)) names += (names.empty() ? "" : " ") + keyName(key);
    if (names.empty()) return;
    names.resize(std::max<size_t>(names.size() + 2, 22), ' ');
    out << "  " << names << text << "\n";
  };
  if (kind == Camera::Kind::Free) {
    line({'W', 'S', 'A', 'D'}, "forward, back, left, right");
    line({PageUp, PageDown}, "up, down");
    line({'I', 'K', 'J', 'L'}, "look up, down, left, right");
    line({Up, Down, Left, Right}, "look up, down, left, right");
    line({Shift}, "five times the speed");
  } else {
    line({'I', 'K', 'J', 'L'}, "turn around the scene");
    line({Up, Down, Left, Right}, "turn around the scene");
  }
  out << "  Home                  start view\n"
      << "  left button           drag to turn the view\n"
      << "  wheel                 " << (kind == Camera::Kind::Free ? "forward, back" : "nearer, farther") << "\n";
  return out.str();
}

}  // namespace kit
