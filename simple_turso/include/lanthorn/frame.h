// What has to be drawn for one picture: the models in view, the lights and their places in tiles of the screen, and the shadow maps.
// Nothing here needs a graphics card, so all of it can be checked without one.
#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "lanthorn/scene.h"

namespace lanthorn {

enum class Shadows { off, normal, soft };
const char* name_of(Shadows shadows);

struct ViewSettings {
  int width = 1280;
  int height = 720;
  Shadows shadows = Shadows::normal;
  int atlas = 4096;  // pixels per side of the common shadow map; a power of two, at least 256
};

constexpr int kMostLights = 4096;     // point and spot lights in view; the brightest are kept
constexpr int kMostDirectional = 8;

struct DrawItem {
  std::uint32_t model;  // place in Scene::model_states()
  std::uint32_t detail;
  float fade;           // 1 is completely there
  float depth;          // along the direction of view, of the middle of the box
};

struct LightItem {
  Light::Kind kind;
  Vec3 position;
  Vec3 direction;  // the way the light goes
  Vec3 color;      // faded out already
  float specular = 1;
  float range = 0;
  float cone = 0;          // spot: cosine of half of the angle
  int shadow = -1;         // place of the first of its faces in Frame::faces, or -1
  float shadow_strength = 1;
};

// One square of the common shadow map.
struct ShadowFace {
  Mat4 matrix;  // from the world to the unit cube of this face
  int x = 0, y = 0, size = 0;
  float texel = 0;      // size of one pixel in units: at distance 1 for point and spot lights, everywhere for directional ones
  float bias = 1;
  float split = 0;      // directional: used up to this depth
  std::uint64_t signature = 0;  // of everything that goes into the pixels
  bool redraw = true;
  std::vector<DrawItem> casters;
};

// Remembers where shadow maps are and what is in them.
class ShadowCache {
 public:
  void clear() { slots_.clear(), size_ = 0; }

 private:
  friend struct FramePlanner;
  struct Slot {
    int x, y, size;
    std::uint64_t signature;
    std::uint64_t used;
  };
  std::map<std::uint64_t, Slot> slots_;  // by light and face
  std::uint64_t frame_ = 0;
  int size_ = 0;  // of the atlas for which the slots are
};

struct Frame {
  int width = 0, height = 0;
  Mat4 view_projection;
  Mat4 inverse_projection;
  Mat4 projection;
  Affine view;  // from the world to the camera
  Vec3 eye;
  Vec3 forward;
  float near = 0.1F, far = 1000;
  bool parallel = false;
  bool flipped = false;
  Vec3 ambient, background;
  Fog fog;
  Shadows shadows = Shadows::normal;
  int atlas = 0;
  std::vector<DrawItem> items;     // models in view
  std::vector<LightItem> lights;   // point and spot lights
  std::vector<LightItem> suns;     // directional lights
  int tile = 32;                   // pixels per side of a tile
  int columns = 0, rows = 0;
  // For each tile, from the bottom row up: place and number of its lights in `tile_lights`.
  std::vector<std::uint32_t> tiles;
  std::vector<std::uint32_t> tile_lights;
  std::vector<ShadowFace> faces;

  std::size_t models = 0;  // in the scene
  std::size_t dropped_lights = 0;
  std::size_t dropped_shadows = 0;
};

// Plans the picture of a camera of the scene; without a camera the frame has no items. The cache may be null: then every shadow map
// has to be drawn.
Frame plan_frame(const Scene& scene, ObjectId camera, const ViewSettings& settings, ShadowCache* cache, Pool* pool = nullptr);

}  // namespace lanthorn
