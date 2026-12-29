#include "figure.h"

#include <algorithm>
#include <cmath>

namespace lanthorn {
namespace {

// All lengths are parts of the height of the figure; y = 0 is the floor.
constexpr float kThigh = 0.235F;
constexpr float kShin = 0.235F;
constexpr float kAnkle = 0.04F;
constexpr float kToes = 0.105F;
constexpr float kHip = 0.51F;
constexpr float kHipSide = 0.05F;
constexpr float kShoulder = 0.79F;
constexpr float kShoulderSide = 0.115F;
constexpr float kUpperArm = 0.155F;
constexpr float kForearm = 0.14F;

enum BoneNumber : std::uint16_t {
  body, hips, spine, chest, neck, head,
  left_upper_arm, left_forearm, left_hand, right_upper_arm, right_forearm, right_hand,
  left_thigh, left_shin, left_foot, right_thigh, right_shin, right_foot,
  bone_count
};

struct Joint {
  const char* name;
  int parent;
  Vec3 place;
};

const std::array<Joint, bone_count>& joints() {
  constexpr float elbow = kShoulder - kUpperArm;
  constexpr float wrist = elbow - kForearm;
  constexpr float knee = kHip - kThigh;
  static const std::array<Joint, bone_count> list{{{"body", -1, {0, 0, 0}},
                                                   {"hips", body, {0, 0.54F, 0}},
                                                   {"spine", hips, {0, 0.6F, 0}},
                                                   {"chest", spine, {0, 0.69F, 0}},
                                                   {"neck", chest, {0, 0.83F, 0}},
                                                   {"head", neck, {0, 0.875F, 0}},
                                                   {"left upper arm", chest, {-kShoulderSide, kShoulder, 0}},
                                                   {"left forearm", left_upper_arm, {-kShoulderSide, elbow, 0}},
                                                   {"left hand", left_forearm, {-kShoulderSide, wrist, 0}},
                                                   {"right upper arm", chest, {kShoulderSide, kShoulder, 0}},
                                                   {"right forearm", right_upper_arm, {kShoulderSide, elbow, 0}},
                                                   {"right hand", right_forearm, {kShoulderSide, wrist, 0}},
                                                   {"left thigh", hips, {-kHipSide, kHip, 0}},
                                                   {"left shin", left_thigh, {-kHipSide, knee, 0}},
                                                   {"left foot", left_shin, {-kHipSide, kAnkle, 0}},
                                                   {"right thigh", hips, {kHipSide, kHip, 0}},
                                                   {"right shin", right_thigh, {kHipSide, knee, 0}},
                                                   {"right foot", right_shin, {kHipSide, kAnkle, 0}}}};
  return list;
}

struct Influence {
  std::uint16_t bone;
  float weight;
};

// One ring of the skin of a limb: an ellipse around its centre.
struct Ring {
  Vec3 centre;
  float wide;  // along x
  float deep;  // along the other direction of the ring
  std::vector<Influence> influences;
};

std::array<std::uint16_t, 4> whole_weights(const std::vector<Influence>& influences) {
  std::array<std::uint16_t, 4> result{};
  float sum = 0;
  for (const Influence& i : influences) sum += i.weight;
  int left = 65535;
  for (std::size_t k = 0; k < influences.size(); ++k) {
    // The last one takes what rounding has left over, so that the sum is exact.
    const int part = k + 1 == influences.size() ? left : std::min(left, static_cast<int>(std::lround(influences[k].weight / sum * 65535.0F)));
    result[k] = static_cast<std::uint16_t>(part);
    left -= part;
  }
  return result;
}

// A closed skin around rings that go from the top down, or from the front to the back for a foot.
void add_limb(Mesh& mesh, const std::vector<Ring>& rings, bool lying, int segments) {
  const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
  const auto count = static_cast<int>(rings.size());
  const auto place = [&](int ring, float angle) {
    const Ring& r = rings[static_cast<std::size_t>(std::clamp(ring, 0, count - 1))];
    const float x = -std::sin(angle) * r.wide;
    const float d = std::cos(angle) * r.deep;
    return r.centre + (lying ? Vec3{x, d, 0} : Vec3{x, 0, -d});
  };
  float along = 0;
  for (int i = 0; i < count; ++i) {
    const Ring& ring = rings[static_cast<std::size_t>(i)];
    if (i > 0) along += length(ring.centre - rings[static_cast<std::size_t>(i - 1)].centre);
    for (int s = 0; s <= segments; ++s) {
      const float share = static_cast<float>(s) / static_cast<float>(segments);
      const float angle = (s == segments ? 0.0F : share) * 2.0F * kPi;
      Vertex v;
      v.position = place(i, angle);
      const Vec3 down = place(i + 1, angle) - place(i - 1, angle);
      // The direction around the limb, also at the ends where a ring can shrink to a point.
      const Vec3 round = lying ? Vec3{-std::cos(angle), -std::sin(angle), 0} : Vec3{-std::cos(angle), 0, std::sin(angle)};
      const Vec3 out = lying ? Vec3{-std::sin(angle), std::cos(angle), 0} : Vec3{-std::sin(angle), 0, -std::cos(angle)};
      Vec3 normal = normalize(cross(round, down), out);
      if (dot(normal, out) < 0) normal = -normal;
      v.normal = normal;
      v.uv = {share * 4.0F * std::max(0.05F, ring.wide) * 8.0F, along * 8.0F};
      const std::array<std::uint16_t, 4> weights = whole_weights(ring.influences);
      for (std::size_t k = 0; k < ring.influences.size(); ++k) v.bones[k] = ring.influences[k].bone;
      v.weights = weights;
      mesh.vertices.push_back(v);
    }
  }
  const auto width = static_cast<std::uint32_t>(segments + 1);
  for (std::uint32_t r = 0; r + 1 < static_cast<std::uint32_t>(count); ++r) {
    for (std::uint32_t s = 0; s + 1 < width; ++s) {
      const std::uint32_t top = first + r * width + s;
      // Rings of a foot run the other way round when seen from outside.
      std::array<std::uint32_t, 6> corners{top + width, top, top + 1, top + width, top + 1, top + width + 1};
      const Vec3 a = mesh.vertices[corners[0]].position;
      const Vec3 b = mesh.vertices[corners[1]].position;
      const Vec3 c = mesh.vertices[corners[2]].position;
      const Vec3 d = mesh.vertices[corners[5]].position;
      Vec3 face = cross(b - a, c - a);
      if (length(face) < 1e-9F) face = cross(c - a, d - a);
      if (dot(face, mesh.vertices[top].normal + mesh.vertices[top + width].normal) < 0) {
        std::swap(corners[1], corners[2]);
        std::swap(corners[4], corners[5]);
      }
      mesh.indices.insert(mesh.indices.end(), corners.begin(), corners.end());
    }
  }
}

void add_body(Mesh& mesh, int segments, float distance) {
  Detail detail;
  detail.distance = distance;
  auto begin = static_cast<std::uint32_t>(mesh.indices.size());
  const auto close_part = [&](std::uint32_t material) {
    const auto end = static_cast<std::uint32_t>(mesh.indices.size());
    detail.parts.push_back({begin, end - begin, material});
    begin = end;
  };
  const Vec3 up{0, 1, 0};
  // Shirt and arms.
  add_limb(mesh,
           {{up * 0.84F, 0.0F, 0.0F, {{chest, 0.6F}, {neck, 0.4F}}},
            {up * 0.838F, 0.035F, 0.032F, {{chest, 0.6F}, {neck, 0.4F}}},
            {up * 0.82F, 0.085F, 0.048F, {{chest, 0.8F}, {left_upper_arm, 0.05F}, {right_upper_arm, 0.05F}, {neck, 0.1F}}},
            {up * 0.785F, 0.108F, 0.06F, {{chest, 0.9F}, {left_upper_arm, 0.05F}, {right_upper_arm, 0.05F}}},
            {up * 0.72F, 0.1F, 0.066F, {{chest, 0.85F}, {spine, 0.15F}}},
            {up * 0.65F, 0.086F, 0.058F, {{chest, 0.4F}, {spine, 0.6F}}},
            {up * 0.59F, 0.085F, 0.056F, {{spine, 0.6F}, {hips, 0.4F}}},
            {up * 0.53F, 0.094F, 0.062F, {{hips, 1.0F}}},
            {up * 0.5F, 0.09F, 0.06F, {{hips, 0.8F}, {left_thigh, 0.1F}, {right_thigh, 0.1F}}},
            {up * 0.495F, 0.0F, 0.0F, {{hips, 1.0F}}}},
           false, segments);
  for (int side = 0; side < 2; ++side) {
    const float x = side == 0 ? -kShoulderSide : kShoulderSide;
    const std::uint16_t upper = side == 0 ? left_upper_arm : right_upper_arm;
    const auto fore = static_cast<std::uint16_t>(upper + 1);
    const float elbow = kShoulder - kUpperArm;
    const float wrist = elbow - kForearm;
    add_limb(mesh,
             {{{x, kShoulder + 0.028F, 0}, 0.0F, 0.0F, {{upper, 0.6F}, {chest, 0.4F}}},
              {{x, kShoulder + 0.02F, 0}, 0.022F, 0.026F, {{upper, 0.6F}, {chest, 0.4F}}},
              {{x, kShoulder - 0.01F, 0}, 0.031F, 0.034F, {{upper, 0.9F}, {chest, 0.1F}}},
              {{x, elbow + 0.04F, 0}, 0.025F, 0.027F, {{upper, 0.95F}, {fore, 0.05F}}},
              {{x, elbow, 0}, 0.024F, 0.025F, {{upper, 0.5F}, {fore, 0.5F}}},
              {{x, elbow - 0.04F, 0}, 0.024F, 0.024F, {{upper, 0.05F}, {fore, 0.95F}}},
              {{x, wrist + 0.005F, 0}, 0.018F, 0.018F, {{fore, 1.0F}}},
              {{x, wrist + 0.004F, 0}, 0.0F, 0.0F, {{fore, 1.0F}}}},
             false, segments);
  }
  close_part(0);
  // Trousers and shoes.
  for (int side = 0; side < 2; ++side) {
    const float x = side == 0 ? -kHipSide : kHipSide;
    const std::uint16_t thigh = side == 0 ? left_thigh : right_thigh;
    const auto shin = static_cast<std::uint16_t>(thigh + 1);
    const float knee = kHip - kThigh;
    add_limb(mesh,
             {{{x, kHip + 0.035F, 0}, 0.0F, 0.0F, {{thigh, 0.3F}, {hips, 0.7F}}},
              {{x, kHip + 0.03F, 0}, 0.035F, 0.04F, {{thigh, 0.3F}, {hips, 0.7F}}},
              {{x, kHip - 0.03F, 0}, 0.046F, 0.055F, {{thigh, 0.8F}, {hips, 0.2F}}},
              {{x, kHip - 0.11F, 0}, 0.042F, 0.047F, {{thigh, 1.0F}}},
              {{x, knee + 0.04F, 0}, 0.036F, 0.038F, {{thigh, 0.95F}, {shin, 0.05F}}},
              {{x, knee, 0}, 0.035F, 0.037F, {{thigh, 0.5F}, {shin, 0.5F}}},
              {{x, knee - 0.05F, 0}, 0.034F, 0.037F, {{thigh, 0.05F}, {shin, 0.95F}}},
              {{x, kAnkle + 0.03F, 0}, 0.026F, 0.028F, {{shin, 1.0F}}},
              {{x, kAnkle + 0.01F, 0}, 0.0F, 0.0F, {{shin, 1.0F}}}},
             false, segments);
  }
  close_part(1);
  for (int side = 0; side < 2; ++side) {
    const float x = side == 0 ? -kHipSide : kHipSide;
    const std::uint16_t foot = side == 0 ? left_foot : right_foot;
    add_limb(mesh,
             {{{x, 0.012F, kToes}, 0.0F, 0.0F, {{foot, 1.0F}}},
              {{x, 0.015F, kToes - 0.006F}, 0.022F, 0.015F, {{foot, 1.0F}}},
              {{x, 0.02F, 0.06F}, 0.03F, 0.02F, {{foot, 1.0F}}},
              {{x, 0.032F, 0.01F}, 0.027F, 0.032F, {{foot, 1.0F}}},
              {{x, 0.032F, -0.02F}, 0.026F, 0.032F, {{foot, 1.0F}}},
              {{x, 0.025F, -0.034F}, 0.0F, 0.0F, {{foot, 1.0F}}}},
             true, segments);
  }
  close_part(2);
  // Head and hands.
  add_limb(mesh,
           {{up * 1.0F, 0.0F, 0.0F, {{head, 1.0F}}},
            {up * 0.993F, 0.024F, 0.027F, {{head, 1.0F}}},
            {up * 0.97F, 0.041F, 0.047F, {{head, 1.0F}}},
            {up * 0.935F, 0.046F, 0.055F, {{head, 1.0F}}},
            {up * 0.9F, 0.041F, 0.05F, {{head, 1.0F}}},
            {up * 0.878F, 0.029F, 0.034F, {{head, 0.7F}, {neck, 0.3F}}},
            {up * 0.865F, 0.025F, 0.026F, {{head, 0.3F}, {neck, 0.7F}}},
            {up * 0.835F, 0.028F, 0.028F, {{neck, 0.7F}, {chest, 0.3F}}},
            {up * 0.834F, 0.0F, 0.0F, {{neck, 0.7F}, {chest, 0.3F}}}},
           false, segments);
  for (int side = 0; side < 2; ++side) {
    const float x = side == 0 ? -kShoulderSide : kShoulderSide;
    const std::uint16_t hand = side == 0 ? left_hand : right_hand;
    const float wrist = kShoulder - kUpperArm - kForearm;
    add_limb(mesh,
             {{{x, wrist + 0.012F, 0}, 0.0F, 0.0F, {{hand, 1.0F}}},
              {{x, wrist + 0.01F, 0}, 0.012F, 0.016F, {{hand, 1.0F}}},
              {{x, wrist - 0.02F, 0}, 0.012F, 0.022F, {{hand, 1.0F}}},
              {{x, wrist - 0.055F, 0}, 0.009F, 0.018F, {{hand, 1.0F}}},
              {{x, wrist - 0.066F, 0}, 0.0F, 0.0F, {{hand, 1.0F}}}},
             false, segments);
  }
  close_part(3);
  mesh.details.push_back(detail);
}

// How far a leg reaches while its foot stands on the ground, and for which part of the round it does so.
constexpr float kReach = 0.138F;
constexpr float kStanding = 0.6F;
constexpr int kKeys = 32;

struct Leg {
  float thigh, shin, foot;  // turns around x in radians, each relative to its parent
};

// `phase` from 0 to 1: the foot is put down in front at 0 and leaves the ground behind at kStanding.
Leg leg_at(float phase, float hip_height) {
  Vec2 ankle{};  // x is forward here
  float pitch = 0;
  if (phase < kStanding) {
    ankle = {kReach - 2 * kReach * phase / kStanding, kAnkle};
  } else {
    const float s = (phase - kStanding) / (1 - kStanding);
    ankle = {-kReach + 2 * kReach * s * s * (3 - 2 * s), kAnkle + 0.09F * std::sin(s * kPi)};
    pitch = radians(20) * std::sin(2 * kPi * s);  // toes down at first, up before the heel touches the ground
  }
  // Two bones of known length between hip and ankle: the law of cosines gives the angle at the hip.
  const float forward = ankle.x;
  const float down = hip_height - ankle.y;
  const float reach = std::min(std::hypot(forward, down), (kThigh + kShin) * 0.9999F);
  const float direction = std::atan2(-forward, down);
  const float bend = std::acos(clamp((kThigh * kThigh + reach * reach - kShin * kShin) / (2 * kThigh * reach), -1, 1));
  const float thigh = direction - bend;  // the knee goes forward
  const float knee_forward = -std::sin(thigh) * kThigh;
  const float knee_down = std::cos(thigh) * kThigh;
  const float shin = std::atan2(-(forward - knee_forward), down - knee_down);
  return {thigh, shin - thigh, pitch - shin};
}

}  // namespace

float walk_length() { return 2 * kReach / kStanding; }

Mesh make_figure(const Shape& shape) {
  Mesh mesh;
  mesh.materials = {"shirt", "trousers", "shoes", "skin"};
  const float height = shape.size.y;
  add_body(mesh, shape.detail == 0 ? 12 : std::min(shape.detail, 64), 0);
  if (shape.detail == 0) add_body(mesh, 5, 12 * height);
  // The first bone carries the size, so that one walk fits figures of every height.
  const auto place = [&](const Vec3& p) { return Vec3{p.x * height, (p.y - 0.5F) * height, p.z * height}; };
  for (Vertex& v : mesh.vertices) v.position = place(v.position);
  for (const Joint& joint : joints()) {
    Bone bone;
    bone.name = joint.name;
    bone.parent = joint.parent;
    if (joint.parent < 0) {
      bone.rest = {{0, -0.5F * height, 0}, {}, {height, height, height}};
    } else {
      bone.rest.position = joint.place - joints()[static_cast<std::size_t>(joint.parent)].place;
    }
    const float small = 1 / height;
    bone.to_bone = Affine({small, 0, 0}, {0, small, 0}, {0, 0, small}, Vec3{0, 0.5F, 0} - joint.place);
    mesh.bones.push_back(bone);
  }
  return mesh;
}

Animation make_walk() {
  Animation walk;
  walk.name = "walk";
  walk.length = 1;
  const Vec3 hips_rest = joints()[hips].place;
  Track body_track{"hips", {}, {}, {}};
  std::array<Track, bone_count> turns;
  for (std::size_t i = 0; i < turns.size(); ++i) turns[i].target = joints()[i].name;
  const auto turn = [&](BoneNumber bone, float time, const Vec3& axis, float angle) { turns[bone].rotations.push_back({time, Quat::around(axis, degrees(angle))}); };
  const Vec3 right{1, 0, 0};
  const Vec3 up{0, 1, 0};
  for (int i = 0; i < kKeys; ++i) {
    const float time = static_cast<float>(i) / static_cast<float>(kKeys);
    // The body is lowest when both feet are on the ground, which happens twice.
    const float lift = -0.028F - 0.004F * std::cos(4 * kPi * (time - 0.05F));
    body_track.positions.push_back({time, hips_rest + up * lift});
    for (int side = 0; side < 2; ++side) {
      const float phase = side == 0 ? time : std::fmod(time + 0.5F, 1.0F);
      const Leg leg = leg_at(phase, kHip + lift);
      const int thigh = side == 0 ? left_thigh : right_thigh;
      turn(static_cast<BoneNumber>(thigh), time, right, leg.thigh);
      turn(static_cast<BoneNumber>(thigh + 1), time, right, leg.shin);
      turn(static_cast<BoneNumber>(thigh + 2), time, right, leg.foot);
      // Each arm swings with the opposite leg.
      const float swing = std::cos(2 * kPi * (phase + 0.2F));
      const int arm = side == 0 ? left_upper_arm : right_upper_arm;
      turn(static_cast<BoneNumber>(arm), time, right, 0.4F * swing);
      turn(static_cast<BoneNumber>(arm + 1), time, right, -0.35F + 0.2F * swing);
    }
    const float sway = std::cos(2 * kPi * (time + 0.2F));
    turn(spine, time, up, 0.05F * sway);
    turn(chest, time, up, 0.08F * sway);
    turn(head, time, up, -0.1F * sway);
  }
  walk.tracks.push_back(body_track);
  for (Track& track : turns) {
    if (!track.rotations.empty()) walk.tracks.push_back(std::move(track));
  }
  return walk;
}

}  // namespace lanthorn
