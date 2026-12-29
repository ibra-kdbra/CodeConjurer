// Movements: values for bones or objects at certain times.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "lanthorn/error.h"
#include "lanthorn/math.h"

namespace lanthorn {

// The movement of one bone or object. Each list can be empty and has growing times otherwise.
struct Track {
  template <typename T>
  struct Key {
    float time;
    T value;
  };
  std::string target;  // name of the bone or object
  std::vector<Key<Vec3>> positions;
  std::vector<Key<Quat>> rotations;
  std::vector<Key<Vec3>> scales;
};

struct Animation {
  std::string name;
  float length = 0;  // seconds; 0 is a still pose
  std::vector<Track> tracks;

  // Throws Error if a number is not finite, a time is outside of the animation or times do not grow.
  void check() const;
};

// Replaces the values of the placement for which the track has keys. Before the first key its value counts, after the last key the
// last one. If the animation repeats, the way from the last key to the first one is interpolated too. `time` must be from 0 to `length`.
void sample(const Track& track, float time, float length, bool repeats, Placement* placement);

// The time inside of an animation, for any time since its start. Takes the same effort for every number.
float time_inside(double time, float length, bool repeats);

// Reads glTF 2.0 or the older binary format. A glTF file can have several.
std::vector<Animation> read_animations(std::string_view file, const std::string& name, const std::function<std::string(const std::string&)>& read);

// Movements that need no file, for example "walk" for the built-in figure.
const std::vector<std::string>& movement_kinds();
Animation make_movement(const std::string& kind);

}  // namespace lanthorn
