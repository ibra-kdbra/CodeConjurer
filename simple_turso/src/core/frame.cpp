#include "lanthorn/frame.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "box_tree.h"
#include "lanthorn/pool.h"

namespace lanthorn {

const char* name_of(Shadows shadows) { return shadows == Shadows::off ? "off" : shadows == Shadows::normal ? "normal" : "soft"; }

namespace {

constexpr int kSmallestFace = 64;

std::uint64_t mix_in(std::uint64_t hash, const void* data, std::size_t size) {
  const auto* bytes = static_cast<const unsigned char*>(data);
  for (std::size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 0x100000001B3ULL;
  return hash;
}
template <typename T>
std::uint64_t mix_in(std::uint64_t hash, const T& value) {
  return mix_in(hash, &value, sizeof value);
}

float fade_at(float distance, float longest, float share) {
  if (!(longest > 0)) return 1;
  if (distance >= longest) return 0;
  return share > 0 ? clamp((longest - distance) / (longest * share), 0, 1) : 1;
}

std::uint32_t level_of(const Scene::ModelState& state, const Vec3& eye) {
  const std::vector<Detail>& details = state.mesh->details;
  if (details.size() < 2) return 0;
  const float d = distance(eye, state.box);
  std::uint32_t level = 0;
  while (level + 1 < details.size() && details[level + 1].distance <= d) ++level;
  return level;
}

// The view matrix of something that stands at `from` and looks along `z`.
Affine look_from(const Vec3& from, const Vec3& x, const Vec3& y, const Vec3& z) {
  return {{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}, {-dot(x, from), -dot(y, from), -dot(z, from)}};
}

// The inverse of the two kinds of projection that exist here.
Mat4 invert_projection(const Mat4& p) {
  const float a = p.column[0].x, b = p.column[1].y, c = p.column[2].z, d = p.column[3].z, w = p.column[2].w;
  if (w != 0) return {{1 / a, 0, 0, 0}, {0, 1 / b, 0, 0}, {0, 0, 0, 1 / d}, {0, 0, 1, -c / d}};
  return {{1 / a, 0, 0, 0}, {0, 1 / b, 0, 0}, {0, 0, 1 / c, 0}, {0, 0, -d / c, 1}};
}

int power_of_two(float value, int low, int high) {
  int result = low;
  while (result < high && static_cast<float>(result) < value) result *= 2;
  return result;
}

}  // namespace

struct FramePlanner {
  const Scene& scene;
  const ViewSettings& settings;
  Frame& frame;
  Pool* pool;

  std::vector<DrawItem> collect(const ViewVolume& volume, std::uint32_t layers, bool casters) const {
    std::vector<std::uint64_t> found;  // object in the high half, place in the low one
    scene.model_tree().visit([&](const Box& box) { return volume.may_see(box); },
                             [&](std::uint32_t part) {
                               const Scene::ModelState& state = scene.model_states()[part];
                               if (casters && !state.model.throws_shadow) return;
                               if ((layers >> scene.layer_of(state.object) & 1U) == 0) return;
                               found.push_back(std::uint64_t{state.object} << 32U | part);
                             });
    // The order of the tree depends on its history, the order of the picture must not.
    std::sort(found.begin(), found.end());
    std::vector<DrawItem> items(found.size());
    const auto describe = [&](std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i) {
        const auto part = static_cast<std::uint32_t>(found[i]);
        const Scene::ModelState& state = scene.model_states()[part];
        const float fade = fade_at(distance(frame.eye, state.box), state.model.draw_distance, state.model.fade);
        items[i] = {part, fade > 0 ? level_of(state, frame.eye) : 0, fade, dot(state.box.centre() - frame.eye, frame.forward)};
      }
    };
    // Shadow faces are collected side by side already; a pool does not split a loop inside of a loop.
    if (pool != nullptr) pool->each(items.size(), 2048, describe);
    else describe(0, items.size());
    items.erase(std::remove_if(items.begin(), items.end(), [](const DrawItem& item) { return !(item.fade > 0); }), items.end());
    return items;
  }

  // --- Lights in view.

  struct Candidate {
    LightItem item;
    std::uint32_t object;
    int face_size;  // 0 without shadow
    float size_on_screen;
    float weight;
    const Light* light;
  };

  void gather(const ViewVolume& volume, std::vector<Candidate>& points, std::vector<Candidate>& suns) const {
    for (const Scene::LightState& state : scene.light_states()) {
      if (state.object == Scene::kNone || !scene.exists(scene.id_of(state.object)) || !scene.shown(scene.id_of(state.object))) continue;
      if (scene.type(scene.id_of(state.object)) != ObjectType::light) continue;
      const Light& light = state.light;
      const Affine& world = scene.world_of(state.object);
      Candidate c{};
      c.object = state.object;
      c.light = &light;
      c.item.kind = light.kind;
      c.item.position = world.origin;
      c.item.direction = normalize(world.z, {0, 0, 1});
      c.item.specular = light.specular;
      c.item.range = light.range;
      c.item.cone = std::cos(radians(light.angle) * 0.5F);
      const float fade = light.kind == Light::Kind::directional ? 1 : fade_at(length(world.origin - frame.eye), light.draw_distance, light.fade);
      c.item.color = light.color * fade;
      c.item.shadow_strength = 1;
      if (!(fade > 0) || c.item.color == Vec3{} || !finite(world)) continue;
      if (light.kind == Light::Kind::directional) {
        c.weight = c.item.color.x + c.item.color.y + c.item.color.z;
        if (light.shadows) c.face_size = light.shadow_size != 0 ? power_of_two(static_cast<float>(light.shadow_size), kSmallestFace, 2048) : 2048;
        c.size_on_screen = 1e30F;
        suns.push_back(c);
        continue;
      }
      if (!(light.range > 0) || !volume.may_see(Sphere{world.origin, light.range})) continue;
      c.weight = (c.item.color.x + c.item.color.y + c.item.color.z) * light.range * light.range;
      const float away = std::max(length(world.origin - frame.eye), light.range * 0.5F);
      c.size_on_screen = light.range / away * frame.projection.column[1].y * static_cast<float>(frame.height);
      if (light.shadows) {
        const int most = light.kind == Light::Kind::spot ? 1024 : 512;
        c.face_size = light.shadow_size != 0 ? power_of_two(static_cast<float>(light.shadow_size), kSmallestFace, 2048)
                                             : power_of_two(c.size_on_screen * 0.5F, kSmallestFace, most);
      }
      points.push_back(c);
    }
    // The brightest first; this does not depend on the camera, so nothing flickers when it moves.
    const auto brighter = [](const Candidate& a, const Candidate& b) { return a.weight != b.weight ? a.weight > b.weight : a.object < b.object; };
    std::sort(points.begin(), points.end(), brighter);
    std::sort(suns.begin(), suns.end(), brighter);
    const auto limit = [&](std::vector<Candidate>& list, std::size_t most) {
      if (list.size() <= most) return;
      frame.dropped_lights += list.size() - most;
      list.resize(most);
    };
    limit(points, kMostLights);
    limit(suns, kMostDirectional);
  }

  // --- Tiles of the screen.

  void assign_tiles() const {
    frame.tile = 32;
    while (((frame.width + frame.tile - 1) / frame.tile) * ((frame.height + frame.tile - 1) / frame.tile) > 8192) frame.tile *= 2;
    frame.columns = (frame.width + frame.tile - 1) / frame.tile;
    frame.rows = (frame.height + frame.tile - 1) / frame.tile;
    std::vector<std::array<int, 4>> rects;
    std::vector<std::uint32_t> counts(static_cast<std::size_t>(frame.columns) * static_cast<std::size_t>(frame.rows), 0);
    const float sx = frame.projection.column[0].x, sy = frame.projection.column[1].y;
    for (const LightItem& light : frame.lights) {
      const Vec3 c = frame.view.point(light.position);
      const float r = light.range * 1.01F;
      float low_x = 1, high_x = -1, low_y = 1, high_y = -1;
      if (!frame.parallel && c.z - r <= frame.near) {
        low_x = low_y = -1, high_x = high_y = 1;
      } else {
        // The corners of the box around the sphere cover everything of it on the screen.
        low_x = low_y = 1e30F, high_x = high_y = -1e30F;
        for (int corner = 0; corner < 4; ++corner) {
          const float z = frame.parallel ? 1 : c.z + ((corner & 1) != 0 ? r : -r);
          const float x = sx * (c.x + ((corner & 2) != 0 ? r : -r)) / z;
          const float y = sy * (c.y + ((corner & 2) != 0 ? r : -r)) / z;
          low_x = std::min(low_x, x), high_x = std::max(high_x, x);
          low_y = std::min(low_y, y), high_y = std::max(high_y, y);
        }
      }
      const auto cell = [&](float v, int pixels, int cells) {
        const float pixel = (clamp(v, -2, 2) * 0.5F + 0.5F) * static_cast<float>(pixels);
        return std::clamp(static_cast<int>(std::floor(pixel / static_cast<float>(frame.tile))), 0, cells - 1);
      };
      std::array<int, 4> rect{cell(low_x, frame.width, frame.columns), cell(high_x, frame.width, frame.columns), cell(low_y, frame.height, frame.rows),
                              cell(high_y, frame.height, frame.rows)};
      if (high_x < -1 || low_x > 1 || high_y < -1 || low_y > 1) rect = {1, 0, 1, 0};
      for (int y = rect[2]; y <= rect[3]; ++y) {
        for (int x = rect[0]; x <= rect[1]; ++x) ++counts[static_cast<std::size_t>(y * frame.columns + x)];
      }
      rects.push_back(rect);
    }
    frame.tiles.assign(counts.size() * 2, 0);
    std::uint32_t total = 0;
    for (std::size_t i = 0; i < counts.size(); ++i) {
      frame.tiles[2 * i] = total;
      total += counts[i];
    }
    frame.tile_lights.assign(total, 0);
    for (std::uint32_t l = 0; l < rects.size(); ++l) {
      for (int y = rects[l][2]; y <= rects[l][3]; ++y) {
        for (int x = rects[l][0]; x <= rects[l][1]; ++x) {
          const auto i = static_cast<std::size_t>(y * frame.columns + x);
          frame.tile_lights[frame.tiles[2 * i] + frame.tiles[2 * i + 1]++] = l;
        }
      }
    }
  }

  // --- Places in the common shadow map: squares whose sides are powers of two, each at a multiple of its side.

  struct Request {
    std::uint64_t key;
    int size;
    std::size_t face;
  };

  static bool free_at(const std::vector<std::uint8_t>& used, int cells, int x, int y, int n) {
    for (int j = y; j < y + n; ++j) {
      for (int i = x; i < x + n; ++i) {
        if (used[static_cast<std::size_t>(j * cells + i)] != 0) return false;
      }
    }
    return true;
  }
  static void take(std::vector<std::uint8_t>& used, int cells, int x, int y, int n) {
    for (int j = y; j < y + n; ++j) std::fill_n(used.begin() + j * cells + x, n, std::uint8_t{1});
  }

  void place(std::vector<Request>& requests, ShadowCache& cache) const {
    const int cells = frame.atlas / kSmallestFace;
    if (cache.size_ != frame.atlas) cache.clear();
    cache.size_ = frame.atlas;
    ++cache.frame_;
    std::stable_sort(requests.begin(), requests.end(), [](const Request& a, const Request& b) { return a.size > b.size; });
    std::vector<std::uint8_t> used(static_cast<std::size_t>(cells) * static_cast<std::size_t>(cells), 0);
    // Maps keep their places while their sizes stay.
    std::vector<const Request*> fresh;
    for (const Request& request : requests) {
      const auto known = cache.slots_.find(request.key);
      if (known != cache.slots_.end() && known->second.size == request.size) {
        known->second.used = cache.frame_;
        take(used, cells, known->second.x / kSmallestFace, known->second.y / kSmallestFace, request.size / kSmallestFace);
      } else {
        if (known != cache.slots_.end()) cache.slots_.erase(known);
        fresh.push_back(&request);
      }
    }
    const auto put = [&](const Request& request) {
      const int n = request.size / kSmallestFace;
      for (int y = 0; y + n <= cells; y += n) {
        for (int x = 0; x + n <= cells; x += n) {
          if (!free_at(used, cells, x, y, n)) continue;
          take(used, cells, x, y, n);
          cache.slots_[request.key] = {x * kSmallestFace, y * kSmallestFace, request.size, 0, cache.frame_};
          return true;
        }
      }
      return false;
    };
    bool fits = true;
    for (const Request* request : fresh) fits = fits && put(*request);
    if (!fits) {
      // Too many holes: everything is placed anew, the largest first, which fits because the sum of the areas does.
      cache.slots_.clear();
      std::fill(used.begin(), used.end(), std::uint8_t{0});
      for (const Request& request : requests) put(request);
    }
    // Maps of lights that are out of view stay as long as nobody needs their place.
    for (auto it = cache.slots_.begin(); it != cache.slots_.end();) {
      if (it->second.used == cache.frame_) {
        ++it;
        continue;
      }
      const int x = it->second.x / kSmallestFace, y = it->second.y / kSmallestFace, n = it->second.size / kSmallestFace;
      if (free_at(used, cells, x, y, n)) {
        take(used, cells, x, y, n);
        ++it;
      } else {
        it = cache.slots_.erase(it);
      }
    }
  }

  // --- Shadow maps.

  void point_faces(Candidate& c, std::vector<Request>& requests) {
    const bool spot = c.item.kind == Light::Kind::spot;
    const int count = spot ? 1 : 6;
    c.item.shadow = static_cast<int>(frame.faces.size());
    const Affine& world = scene.world_of(c.object);
    for (int f = 0; f < count; ++f) {
      Vec3 z;
      Vec3 up{0, 1, 0};
      float angle = 90;
      if (spot) {
        z = c.item.direction;
        up = normalize(world.y, {0, 1, 0});
        angle = c.light->angle;
      } else {
        z[f / 2] = f % 2 == 0 ? 1.0F : -1.0F;
        if (f / 2 == 1) up = {0, 0, 1};
      }
      const Vec3 x = normalize(cross(up, z), perpendicular(z));
      const Vec3 y = cross(z, x);
      const auto size = static_cast<float>(c.face_size);
      // A few pixels more on every side, so that smoothing does not leave the face.
      const float half = std::tan(radians(std::min(angle, 170.0F)) * 0.5F) * size / (size - 8);
      const float near = std::max(c.item.range * 0.002F, 0.01F);
      ShadowFace face;
      face.matrix = perspective(degrees(std::atan(half)) * 2, 1, near, std::max(c.item.range, near * 2)) * Mat4(look_from(c.item.position, x, y, z));
      face.size = c.face_size;
      face.texel = 2 * half / size;
      face.bias = c.light->bias;
      requests.push_back({(std::uint64_t{c.object} << 8U) | static_cast<std::uint64_t>(f), c.face_size, frame.faces.size()});
      frame.faces.push_back(std::move(face));
    }
  }

  void sun_faces(Candidate& c, std::vector<Request>& requests) {
    const Vec3 z = c.item.direction;
    const Vec3 x = normalize(cross({0, 1, 0}, z), {1, 0, 0});
    const Vec3 y = cross(z, x);
    const float reach = std::min(std::max(c.light->shadow_distance, frame.near * 2), frame.far);
    const float splits[3] = {frame.near, reach * 0.25F, reach};
    const float tx = 1 / frame.projection.column[0].x, ty = 1 / frame.projection.column[1].y;
    Box all;
    for (const Scene::ModelState& state : scene.model_states()) {
      if (state.object != Scene::kNone && state.model.throws_shadow) all.add(state.box);
    }
    c.item.shadow = static_cast<int>(frame.faces.size());
    for (int cascade = 0; cascade < 2; ++cascade) {
      const float a = splits[cascade], b = splits[cascade + 1];
      // A sphere around the slice has the same size wherever the camera looks, so the shadow edges do not crawl when it turns.
      const float mid = frame.parallel ? (a + b) * 0.5F : std::min(b, (a + b) * 0.5F * (1 + tx * tx + ty * ty));
      const float corner = frame.parallel ? std::hypot(tx, ty) : std::hypot(tx, ty) * b;
      const float radius = std::max(std::hypot(corner, b - mid), 0.1F);
      const Vec3 centre = frame.eye + frame.forward * mid;
      const float texel = 2 * radius / static_cast<float>(c.face_size);
      const float u = std::floor(dot(centre, x) / texel) * texel;
      const float v = std::floor(dot(centre, y) / texel) * texel;
      const float w = dot(centre, z);
      float near = w - radius;
      if (!all.empty()) {
        const Vec3 middle = all.centre(), half = all.half();
        near = std::min(near, dot(middle, z) - (std::fabs(z.x) * half.x + std::fabs(z.y) * half.y + std::fabs(z.z) * half.z));
      }
      near = std::floor(near) - 1;
      const float far = std::ceil(w + radius) + 1;
      ShadowFace face;
      face.matrix = parallel(2 * radius, 2 * radius, near, far) * Mat4(look_from(x * u + y * v, x, y, z));
      face.size = c.face_size;
      face.texel = texel;
      face.bias = c.light->bias;
      face.split = b;
      requests.push_back({(std::uint64_t{c.object} << 8U) | static_cast<std::uint64_t>(cascade), c.face_size, frame.faces.size()});
      frame.faces.push_back(std::move(face));
    }
  }

  void shadows(std::vector<Candidate>& points, std::vector<Candidate>& suns, ShadowCache* cache) {
    std::vector<Candidate*> with;
    for (Candidate& c : suns) {
      if (c.face_size != 0) with.push_back(&c);
    }
    for (Candidate& c : points) {
      if (c.face_size != 0) with.push_back(&c);
    }
    if (settings.shadows == Shadows::off) return;
    const auto area = [](const Candidate& c) {
      const std::uint64_t faces = c.item.kind == Light::Kind::point ? 6 : c.item.kind == Light::Kind::spot ? 1 : 2;
      return faces * static_cast<std::uint64_t>(c.face_size) * static_cast<std::uint64_t>(c.face_size);
    };
    const std::uint64_t room = static_cast<std::uint64_t>(frame.atlas) * static_cast<std::uint64_t>(frame.atlas);
    for (Candidate* c : with) c->face_size = std::min(c->face_size, frame.atlas / 2);
    std::uint64_t wanted = 0;
    for (const Candidate* c : with) wanted += area(*c);
    for (int largest = 2048; wanted > room && largest > kSmallestFace; largest /= 2) {
      wanted = 0;
      for (Candidate* c : with) {
        c->face_size = std::min(c->face_size, largest / 2);
        wanted += area(*c);
      }
    }
    // Still too much: the smallest on the screen lose their shadow.
    std::stable_sort(with.begin(), with.end(), [](const Candidate* a, const Candidate* b) { return a->size_on_screen > b->size_on_screen; });
    while (wanted > room && !with.empty()) {
      wanted -= area(*with.back());
      with.pop_back();
      ++frame.dropped_shadows;
    }
    std::vector<Request> requests;
    for (Candidate* c : with) {
      if (c->item.kind == Light::Kind::directional) sun_faces(*c, requests);
      else point_faces(*c, requests);
    }

    const auto fill = [&](std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i) frame.faces[i].casters = collect(ViewVolume(frame.faces[i].matrix), kAllLayers, true);
    };
    // The volume of a directional light starts before everything that can throw into it, so it needs no special case.
    if (pool != nullptr) pool->each(frame.faces.size(), 4, fill);
    else fill(0, frame.faces.size());

    ShadowCache local;
    ShadowCache& kept = cache != nullptr ? *cache : local;
    place(requests, kept);
    for (const Request& request : requests) {
      ShadowCache::Slot& slot = kept.slots_.at(request.key);
      ShadowFace& face = frame.faces[request.face];
      face.x = slot.x;
      face.y = slot.y;
      std::uint64_t hash = mix_in(0xCBF29CE484222325ULL, face.matrix);
      hash = mix_in(hash, face.bias);
      for (const DrawItem& item : face.casters) {
        const Scene::ModelState& state = scene.model_states()[item.model];
        const std::uint32_t generation = scene.id_of(state.object).generation;
        hash = mix_in(hash, state.object);
        hash = mix_in(hash, generation);
        hash = mix_in(hash, state.revision);
        hash = mix_in(hash, state.mesh_revision);
        hash = mix_in(hash, item.detail);
        hash = mix_in(hash, item.fade);
        const MeshEntry& entry = scene.mesh_at(state.model.mesh.place);
        hash = mix_in(hash, entry.revision);
        for (const MaterialId id : state.model.materials) {
          if (const MaterialEntry* material = scene.material_at(id)) hash = mix_in(hash, material->revision);
        }
      }
      hash |= 1;  // 0 stands for "nothing drawn yet"
      face.redraw = slot.signature != hash;
      face.signature = hash;
      slot.signature = hash;
    }
    for (std::vector<Candidate>* list : {&points, &suns}) {
      for (Candidate& c : *list) {
        if (std::find(with.begin(), with.end(), &c) == with.end()) c.item.shadow = -1;
      }
    }
  }
};

Frame plan_frame(const Scene& scene, ObjectId camera_id, const ViewSettings& settings, ShadowCache* cache, Pool* pool) {
  if (settings.width < 1 || settings.height < 1 || settings.width > kLargestPicture || settings.height > kLargestPicture) throw Error("the size of a picture must be from 1 to 16384");
  if (settings.atlas < 256 || settings.atlas > 16384 || (settings.atlas & (settings.atlas - 1)) != 0) throw Error("the shadow map must have a side of a power of two from 256 to 16384");
  scene.settle();
  Frame frame;
  frame.width = settings.width;
  frame.height = settings.height;
  frame.ambient = scene.ambient();
  frame.background = scene.background();
  frame.fog = scene.fog();
  frame.shadows = settings.shadows;
  frame.atlas = settings.atlas;
  for (const Scene::ModelState& state : scene.model_states()) frame.models += state.object != Scene::kNone ? 1U : 0U;
  if (!scene.exists(camera_id)) return frame;

  const Camera& camera = scene.camera(camera_id);
  const Affine world = scene.world(camera_id);
  const Vec3 z = normalize(world.z, {0, 0, 1});
  const Vec3 x = normalize(cross(world.y, z), perpendicular(z));
  const Vec3 y = cross(z, x);
  frame.eye = world.origin;
  frame.forward = z;
  frame.near = camera.near;
  frame.far = camera.far;
  frame.parallel = camera.parallel;
  frame.flipped = camera.flipped;
  frame.view = look_from(world.origin, x, y, z);
  const float aspect = static_cast<float>(settings.width) / static_cast<float>(settings.height);
  frame.projection = camera.parallel ? parallel(camera.height * aspect, camera.height, camera.near, camera.far) : perspective(camera.fov, aspect, camera.near, camera.far);
  const Mat4 upright = frame.projection * Mat4(frame.view);
  const ViewVolume volume(upright);
  if (camera.flipped) frame.projection.column[1].y = -frame.projection.column[1].y;
  frame.view_projection = frame.projection * Mat4(frame.view);
  frame.inverse_projection = invert_projection(frame.projection);

  FramePlanner planner{scene, settings, frame, pool};
  frame.items = planner.collect(volume, camera.layers, false);
  std::vector<FramePlanner::Candidate> points, suns;
  planner.gather(volume, points, suns);
  planner.shadows(points, suns, cache);
  for (const auto& c : points) frame.lights.push_back(c.item);
  for (const auto& c : suns) frame.suns.push_back(c.item);
  planner.assign_tiles();
  return frame;
}

}  // namespace lanthorn
