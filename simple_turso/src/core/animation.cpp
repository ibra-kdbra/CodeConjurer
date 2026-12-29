#include "lanthorn/animation.h"

#include <algorithm>
#include <cmath>

#include "figure.h"

namespace lanthorn {
namespace {

Vec3 between(const Vec3& a, const Vec3& b, float share) { return mix(a, b, share); }
Quat between(const Quat& a, const Quat& b, float share) { return slerp(a, b, share); }

template <typename T>
T value_at(const std::vector<Track::Key<T>>& keys, float time, float length, bool repeats) {
  const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float t, const Track::Key<T>& key) { return t < key.time; });
  if (next != keys.begin() && next != keys.end()) {
    const Track::Key<T>& before = next[-1];
    return between(before.value, next->value, (time - before.time) / (next->time - before.time));
  }
  const Track::Key<T>& first = keys.front();
  const Track::Key<T>& last = keys.back();
  if (!repeats) return next == keys.begin() ? first.value : last.value;
  const float gap = first.time + length - last.time;
  if (!(gap > 0)) return next == keys.begin() ? first.value : last.value;
  const float since = next == keys.begin() ? time + length - last.time : time - last.time;
  return between(last.value, first.value, clamp(since / gap, 0, 1));
}

template <typename T>
void check_keys(const std::string& target, const std::vector<Track::Key<T>>& keys, float length) {
  float last = 0;
  for (const Track::Key<T>& key : keys) {
    if (!std::isfinite(key.time) || !finite(key.value)) throw Error("the movement of '" + target + "' has a number that is not finite");
    if (key.time < last) throw Error("the times for '" + target + "' do not grow");
    if (key.time > length) throw Error("the movement of '" + target + "' has a key after the end of the animation");
    last = key.time;
  }
}

}  // namespace

void Animation::check() const {
  if (!std::isfinite(length) || length < 0) throw Error("the length of an animation must be 0 or more");
  for (const Track& track : tracks) {
    check_keys(track.target, track.positions, length);
    check_keys(track.target, track.rotations, length);
    check_keys(track.target, track.scales, length);
  }
}

void sample(const Track& track, float time, float length, bool repeats, Placement* placement) {
  if (!track.positions.empty()) placement->position = value_at(track.positions, time, length, repeats);
  if (!track.rotations.empty()) placement->rotation = value_at(track.rotations, time, length, repeats);
  if (!track.scales.empty()) placement->scale = value_at(track.scales, time, length, repeats);
}

float time_inside(double time, float length, bool repeats) {
  if (!(length > 0) || !std::isfinite(time)) return 0;
  if (!repeats) return static_cast<float>(std::clamp(time, 0.0, double{length}));
  double rest = std::fmod(time, double{length});
  if (rest < 0) rest += length;
  return clamp(static_cast<float>(rest), 0, length);
}

const std::vector<std::string>& movement_kinds() {
  static const std::vector<std::string> kinds{"turn", "walk"};
  return kinds;
}

Animation make_movement(const std::string& kind) {
  if (kind == "walk") return make_walk();
  if (kind == "turn") {
    // Once around in four seconds. The target without a name is the object itself.
    Animation turn{"turn", 4, {Track{}}};
    for (int i = 0; i < 4; ++i) turn.tracks[0].rotations.push_back({static_cast<float>(i), Quat::around({0, 1, 0}, static_cast<float>(i) * 90.0F)});
    return turn;
  }
  throw Error("there is no movement '" + kind + "'");
}

}  // namespace lanthorn
