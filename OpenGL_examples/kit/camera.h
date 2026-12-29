// The camera of the examples: it flies freely, or it circles around a point.
#pragma once
#include <glm/glm.hpp>
#include <set>

#include "kit/commandline.h"
#include "kit/controls.h"

namespace kit {

class Camera {
 public:
  enum class Kind {
    Free,   // W A S D, I J K L, mouse
    Orbit,  // arrow keys and mouse turn it around the target
    Own     // the example moves it
  };

  Kind kind = Kind::Free;
  float speed = 6;           // units per second
  float fieldOfView = 50;    // degrees, along the shorter side of the picture
  float nearPlane = 0.1f, farPlane = 200;
  bool level = false;        // W and S stay at the same height, as when walking
  float leastDistance = 1, mostDistance = 100;  // of an orbit

  void look(const View& view);
  void turn(float yawDegrees, float pitchDegrees);  // up and down to 89 degrees
  void move(const glm::vec3& rightUpForward);       // in units, along the axes of the camera
  void zoom(float steps);                           // of the mouse wheel
  void place(const glm::vec3& eye);                 // keeps the direction

  const glm::vec3& eye() const { return eye_; }
  glm::vec3 forward() const;
  glm::vec3 right() const;
  View view() const { return {eye_, eye_ + forward() * distance_}; }
  float pitch() const { return pitch_; }

  glm::mat4 viewFromWorld() const;
  glm::mat4 clipFromView(float aspect) const;

 private:
  glm::vec3 eye_{0, 0, 5};
  float yaw_ = 0, pitch_ = 0;  // degrees; 0, 0 looks along -z
  float distance_ = 5;         // to the target
};

// Turns the keys that are held into movement.
class CameraKeys {
 public:
  static bool knows(Key key, Camera::Kind kind);
  void press(Key key) { held_.insert(key); }
  void release(Key key) { held_.erase(key); }
  void releaseAll() { held_.clear(); }
  void step(Camera& camera, double seconds) const;
  // Lines for --keys; keys for which `taken` is true belong to the example.
  static std::string list(Camera::Kind kind, const Controls& taken);

 private:
  std::set<Key> held_;
};

}  // namespace kit
