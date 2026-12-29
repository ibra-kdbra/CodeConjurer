#include "lanthorn/scene.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_set>

#include "box_tree.h"
#include "lanthorn/pool.h"

namespace lanthorn {
namespace {

[[noreturn]] void gone(const char* what) { throw Error(std::string("this ") + what + " does not exist any more"); }

void require(bool condition, const char* text) {
  if (!condition) throw Error(text);
}
bool share(float value) { return value >= 0 && value <= 1; }
bool color(const Vec3& c) { return finite(c) && c.x >= 0 && c.y >= 0 && c.z >= 0; }

void check_light(const Light& light) {
  require(light.kind == Light::Kind::directional || light.kind == Light::Kind::point || light.kind == Light::Kind::spot, "this kind of light does not exist");
  require(color(light.color), "the colour of a light must be finite and not negative");
  require(std::isfinite(light.specular) && light.specular >= 0, "the specular strength of a light must be 0 or more");
  require(std::isfinite(light.range) && light.range > 0, "the range of a light must be above 0");
  require(light.angle > 0 && light.angle <= 179, "the angle of a spot light must be above 0 and at most 179");
  require(std::isfinite(light.bias) && light.bias >= 0, "the bias of a light must be 0 or more");
  require(light.shadow_size == 0 || (light.shadow_size >= 64 && light.shadow_size <= 2048), "the size of a shadow map must be 0 or from 64 to 2048");
  require(std::isfinite(light.shadow_distance) && light.shadow_distance > 0, "the shadow distance of a light must be above 0");
  require(std::isfinite(light.draw_distance) && light.draw_distance >= 0, "the draw distance must be 0 or more");
  require(share(light.fade), "the fade must be from 0 to 1");
}

void check_camera(const Camera& camera) {
  require(camera.fov >= 1 && camera.fov <= 170, "the field of view must be from 1 to 170");
  require(std::isfinite(camera.near) && std::isfinite(camera.far) && camera.near < camera.far, "a camera needs a near distance below the far one");
  require(camera.parallel || camera.near > 0, "the near distance of a camera must be above 0");
  require(std::isfinite(camera.height) && camera.height > 0, "the height of a camera must be above 0");
}

void check_material(const Material& m) {
  require(color(m.color) && color(m.specular) && color(m.glow), "the colours of a material must be finite and not negative");
  require(share(m.alpha), "the alpha of a material must be from 0 to 1");
  require(std::isfinite(m.shininess) && m.shininess >= 0, "the shininess of a material must be 0 or more");
  require(std::isfinite(m.repeat.x) && std::isfinite(m.repeat.y), "the repeat of a material must be finite");
  require(std::isfinite(m.depth_offset), "the depth offset of a material must be finite");
  for (const PictureSource* source : {&m.picture, &m.normals}) {
    if (const Pattern* pattern = std::get_if<Pattern>(source)) {
      const auto& kinds = pattern_kinds();
      require(std::find(kinds.begin(), kinds.end(), pattern->kind) != kinds.end(), "there is no such pattern");
      require(pattern->size >= 1 && pattern->size <= 2048, "the size of a pattern must be from 1 to 2048");
    }
  }
}

template <typename Table>
std::uint32_t free_slot(Table& table, const std::string& name, const char* what) {
  if (name.empty()) throw Error(std::string("the name of ") + what + " is empty");
  if (table.names.count(name) != 0) throw Error(std::string("the name '") + name + "' is taken already by " + what);
  if (!table.unused.empty()) return *table.unused.begin();
  table.slots.emplace_back();
  table.unused.insert(static_cast<std::uint32_t>(table.slots.size() - 1));
  return *table.unused.begin();
}

// The place from free_slot is taken only once its entry is there.
template <typename Table>
void take_slot(Table& table, std::uint32_t place) {
  table.slots[place].alive = true;
  table.names.emplace(table.slots[place].entry.name, place);
  table.unused.erase(place);
}

template <typename Table, typename Tag>
auto& entry_of(Table& table, Id<Tag> id, const char* what) {
  auto& slots = table.slots;
  if (id.place >= slots.size() || !slots[id.place].alive || slots[id.place].generation != id.generation) gone(what);
  return slots[id.place].entry;
}

template <typename IdType, typename Table>
std::vector<IdType> ids_of(const Table& table) {
  std::vector<IdType> result;
  result.reserve(table.names.size());
  for (std::uint32_t i = 0; i < table.slots.size(); ++i) {
    if (table.slots[i].alive) result.push_back({i, table.slots[i].generation});
  }
  return result;
}

template <typename IdType, typename Table>
IdType find_name(const Table& table, std::string_view name) {
  const auto found = table.names.find(std::string(name));
  if (found == table.names.end()) return {};
  return {found->second, table.slots[found->second].generation};
}

template <typename Table>
void release_slot(Table& table, std::uint32_t place) {
  table.names.erase(table.slots[place].entry.name);
  table.unused.insert(place);
  table.slots[place].entry = {};
  table.slots[place].alive = false;
  ++table.slots[place].generation;
}

Placement mix(const Placement& a, const Placement& b, float weight) {
  if (weight >= 1) return b;
  return {lanthorn::mix(a.position, b.position, weight), slerp(a.rotation, b.rotation, weight), lanthorn::mix(a.scale, b.scale, weight)};
}

// Players in the order in which they cover each other.
void layer_order(const std::vector<Player>& players, std::vector<std::uint32_t>& order) {
  order.resize(players.size());
  if (players.size() == 1) {  // by far the most frequent case
    order[0] = 0;
    return;
  }
  std::iota(order.begin(), order.end(), 0U);
  if (order.size() > 1) {
    std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) { return players[a].layer < players[b].layer; });
  }
}

// Loops over very many objects spend their time waiting for memory; this asks for it some steps ahead.
inline void fetch_early(const void* address) {
#if defined(__GNUC__)
  __builtin_prefetch(address);
#else
  (void)address;
#endif
}
constexpr std::size_t kAhead = 12;

}  // namespace

const char* name_of(ObjectType type) {
  switch (type) {
    case ObjectType::group: return "group";
    case ObjectType::model: return "model";
    case ObjectType::light: return "light";
    case ObjectType::camera: return "camera";
  }
  return "";
}

bool operator==(const Material& a, const Material& b) {
  return a.color == b.color && a.alpha == b.alpha && a.specular == b.specular && a.shininess == b.shininess && a.glow == b.glow && a.picture == b.picture &&
         a.normals == b.normals && a.repeat == b.repeat && a.blend == b.blend && a.sides == b.sides && a.depth_test == b.depth_test &&
         a.depth_write == b.depth_write && a.depth_offset == b.depth_offset && a.lit == b.lit;
}

Scene::Scene() : tree_(std::make_unique<BoxTree>()) {}
Scene::~Scene() = default;
Scene::Scene(Scene&&) noexcept = default;
Scene& Scene::operator=(Scene&&) noexcept = default;

void Scene::each(std::size_t count, std::size_t grain, const std::function<void(std::size_t, std::size_t)>& work) const {
  if (pool_ != nullptr) {
    pool_->each(count, grain, work);
  } else if (count > 0) {
    for (std::size_t begin = 0; begin < count; begin += grain) work(begin, std::min(count, begin + grain));
  }
}

// --- Meshes, materials, animations

MeshId Scene::add_mesh(const std::string& name, std::shared_ptr<const Mesh> mesh, std::vector<Material> materials, MeshSource source) {
  require(mesh != nullptr, "a mesh is missing");
  for (const Material& material : materials) check_material(material);
  const std::uint32_t place = free_slot(meshes_, name, "a mesh");
  materials.resize(mesh->materials.size());
  meshes_.slots[place].entry = {name, std::move(source), std::move(mesh), std::move(materials), ++revision_};
  take_slot(meshes_, place);
  return {place, meshes_.slots[place].generation};
}

MeshId Scene::add_shape(const std::string& name, const Shape& shape) {
  std::vector<Material> materials;
  Mesh mesh = make_shape(shape);
  for (const std::string& part : mesh.materials) {
    Material material;
    if (part == "bark") {
      material.color = {0.4F, 0.28F, 0.18F};
    } else if (part == "leaves") {
      material.color = {0.3F, 0.52F, 0.16F};
      material.sides = Sides::both;
    } else if (part == "shirt") {
      material.color = {0.55F, 0.2F, 0.2F};
    } else if (part == "trousers") {
      material.color = {0.2F, 0.24F, 0.36F};
    } else if (part == "shoes") {
      material.color = {0.14F, 0.11F, 0.1F};
    } else if (part == "skin") {
      material.color = {0.78F, 0.57F, 0.45F};
    } else {
      material.color = {0.8F, 0.8F, 0.8F};
    }
    materials.push_back(material);
  }
  return add_mesh(name, std::make_shared<const Mesh>(std::move(mesh)), std::move(materials), shape);
}

MaterialId Scene::add_material(const std::string& name, const Material& material) {
  check_material(material);
  const std::uint32_t place = free_slot(materials_, name, "a material");
  materials_.slots[place].entry = {name, material, ++revision_};
  take_slot(materials_, place);
  return {place, materials_.slots[place].generation};
}

AnimationId Scene::add_animation(const std::string& name, std::shared_ptr<const Animation> animation, AnimationSource source) {
  require(animation != nullptr, "an animation is missing");
  animation->check();
  const std::uint32_t place = free_slot(animations_, name, "an animation");
  animations_.slots[place].entry = {name, std::move(source), std::move(animation), ++revision_};
  take_slot(animations_, place);
  return {place, animations_.slots[place].generation};
}

void Scene::replace_mesh(MeshId id, std::shared_ptr<const Mesh> mesh, std::vector<Material> materials) {
  MeshEntry& entry = entry_of(meshes_, id, "mesh");
  require(mesh != nullptr, "a mesh is missing");
  for (const Material& material : materials) check_material(material);
  materials.resize(mesh->materials.size());
  entry.mesh = std::move(mesh);
  entry.materials = std::move(materials);
  entry.revision = ++revision_;
  for (std::uint32_t i = 0; i < models_.size(); ++i) {
    ModelState& state = models_[i];
    if (state.object == kNone || state.model.mesh != id) continue;
    state.mesh = entry.mesh;
    state.mesh_revision = entry.revision;
    mark_pose(i);
    mark_model(i);
  }
  structure_changed();  // the names of bones can be others now
}

void Scene::replace_animation(AnimationId id, std::shared_ptr<const Animation> animation) {
  AnimationEntry& entry = entry_of(animations_, id, "animation");
  require(animation != nullptr, "an animation is missing");
  animation->check();
  entry.animation = std::move(animation);
  entry.revision = ++revision_;
  for (std::uint32_t i = 0; i < models_.size(); ++i) {
    if (models_[i].object != kNone && objects_[models_[i].object].players) mark_pose(i);
  }
  structure_changed();
}

void Scene::set_material(MaterialId id, const Material& material) {
  MaterialEntry& entry = entry_of(materials_, id, "material");
  check_material(material);
  if (entry.material == material) return;
  entry.material = material;
  entry.revision = ++revision_;
}

void Scene::remove(MeshId id) {
  entry_of(meshes_, id, "mesh");
  for (const ModelState& state : models_) require(state.object == kNone || state.model.mesh != id, "an object uses this mesh");
  release_slot(meshes_, id.place);
  ++revision_;
}

void Scene::remove(MaterialId id) {
  entry_of(materials_, id, "material");
  for (const ModelState& state : models_) {
    const std::vector<MaterialId>& used = state.model.materials;
    require(state.object == kNone || std::find(used.begin(), used.end(), id) == used.end(), "an object uses this material");
  }
  release_slot(materials_, id.place);
  ++revision_;
}

void Scene::remove(AnimationId id) {
  entry_of(animations_, id, "animation");
  for (const Object& object : objects_) {
    if (!object.alive || !object.players) continue;
    for (const Player& player : *object.players) require(player.animation != id, "an object uses this animation");
  }
  release_slot(animations_, id.place);
  ++revision_;
}

const MeshEntry& Scene::mesh(MeshId id) const { return entry_of(meshes_, id, "mesh"); }
const MaterialEntry& Scene::material(MaterialId id) const { return entry_of(materials_, id, "material"); }
const AnimationEntry& Scene::animation(AnimationId id) const { return entry_of(animations_, id, "animation"); }
std::vector<MeshId> Scene::meshes() const { return ids_of<MeshId>(meshes_); }
std::vector<MaterialId> Scene::materials() const { return ids_of<MaterialId>(materials_); }
std::vector<AnimationId> Scene::animations() const { return ids_of<AnimationId>(animations_); }
MeshId Scene::find_mesh(std::string_view name) const { return find_name<MeshId>(meshes_, name); }
MaterialId Scene::find_material(std::string_view name) const { return find_name<MaterialId>(materials_, name); }
AnimationId Scene::find_animation(std::string_view name) const { return find_name<AnimationId>(animations_, name); }

const MaterialEntry* Scene::material_at(MaterialId id) const {
  if (id.place >= materials_.slots.size() || !materials_.slots[id.place].alive || materials_.slots[id.place].generation != id.generation) return nullptr;
  return &materials_.slots[id.place].entry;
}

// --- The tree

const Scene::Object& Scene::object(ObjectId id) const {
  if (!exists(id)) gone("object");
  return objects_[id.place];
}
Scene::Object& Scene::object(ObjectId id) {
  if (!exists(id)) gone("object");
  return objects_[id.place];
}

bool Scene::exists(ObjectId id) const { return id.place < objects_.size() && objects_[id.place].alive && objects_[id.place].generation == id.generation; }

std::uint32_t Scene::create(const std::string& name, ObjectType type, ObjectId parent) {
  const std::uint32_t parent_place = parent ? (object(parent), parent.place) : kNone;
  std::uint32_t place = 0;
  if (free_.empty()) {
    place = static_cast<std::uint32_t>(objects_.size());
    objects_.emplace_back();
  } else {
    place = free_.back();
    free_.pop_back();
  }
  const std::uint32_t generation = objects_[place].generation;
  objects_[place] = Object();
  Object& created = objects_[place];
  created.generation = generation;
  created.name = name;
  created.type = type;
  created.alive = true;
  link(place, parent_place);
  ++count_;
  structure_changed();
  mark(place);
  return place;
}

void Scene::link(std::uint32_t child, std::uint32_t parent) {
  std::uint32_t& first = parent == kNone ? first_root_ : objects_[parent].first_child;
  std::uint32_t& last = parent == kNone ? last_root_ : objects_[parent].last_child;
  Object& object = objects_[child];
  object.parent = parent;
  object.previous = last;
  object.next = kNone;
  (last == kNone ? first : objects_[last].next) = child;
  last = child;
}

void Scene::unlink(std::uint32_t child) {
  Object& object = objects_[child];
  std::uint32_t& first = object.parent == kNone ? first_root_ : objects_[object.parent].first_child;
  std::uint32_t& last = object.parent == kNone ? last_root_ : objects_[object.parent].last_child;
  (object.previous == kNone ? first : objects_[object.previous].next) = object.next;
  (object.next == kNone ? last : objects_[object.next].previous) = object.previous;
}

// The next object of a walk that meets parents before their children. The walk ends with kNone after everything below `root`.
std::uint32_t Scene::next_in_tree(std::uint32_t object, std::uint32_t root) const {
  if (objects_[object].first_child != kNone) return objects_[object].first_child;
  while (object != root) {
    if (objects_[object].next != kNone) return objects_[object].next;
    object = objects_[object].parent;
    if (object == kNone) return kNone;
  }
  return kNone;
}

void Scene::structure_changed() {
  ++revision_;
  if (animators_.empty()) return;
  targets_known_ = false;
  movement_stale_ = true;
}

ObjectId Scene::add_group(const std::string& name, ObjectId parent) {
  const std::uint32_t place = create(name, ObjectType::group, parent);
  return id_of(place);
}

void Scene::check(const Model& model) const {
  mesh(model.mesh);
  for (const MaterialId id : model.materials) {
    if (id) material(id);
  }
  require(std::isfinite(model.draw_distance) && model.draw_distance >= 0, "the draw distance must be 0 or more");
  require(share(model.fade), "the fade must be from 0 to 1");
}

ObjectId Scene::add_model(const std::string& name, const Model& model, ObjectId parent) {
  check(model);
  const std::uint32_t place = create(name, ObjectType::model, parent);
  std::uint32_t part = 0;
  if (free_models_.empty()) {
    part = static_cast<std::uint32_t>(models_.size());
    models_.emplace_back();
  } else {
    part = free_models_.back();
    free_models_.pop_back();
  }
  objects_[place].part = part;
  ModelState& state = models_[part];
  state = ModelState();
  state.model = model;
  state.object = place;
  const MeshEntry& entry = meshes_.slots[model.mesh.place].entry;
  state.mesh = entry.mesh;
  state.mesh_revision = entry.revision;
  mark_pose(part);
  mark_model(part);
  return id_of(place);
}

ObjectId Scene::add_light(const std::string& name, const Light& light, ObjectId parent) {
  check_light(light);
  const std::uint32_t place = create(name, ObjectType::light, parent);
  std::uint32_t part = 0;
  if (free_lights_.empty()) {
    part = static_cast<std::uint32_t>(lights_.size());
    lights_.emplace_back();
  } else {
    part = free_lights_.back();
    free_lights_.pop_back();
  }
  objects_[place].part = part;
  lights_[part] = {light, place, revision_, false};
  return id_of(place);
}

ObjectId Scene::add_camera(const std::string& name, const Camera& camera, ObjectId parent) {
  check_camera(camera);
  const std::uint32_t place = create(name, ObjectType::camera, parent);
  if (free_cameras_.empty()) {
    objects_[place].part = static_cast<std::uint32_t>(cameras_.size());
    cameras_.push_back(camera);
  } else {
    objects_[place].part = free_cameras_.back();
    free_cameras_.pop_back();
    cameras_[objects_[place].part] = camera;
  }
  return id_of(place);
}

void Scene::destroy(std::uint32_t place) {
  Object& object = objects_[place];
  if (object.type == ObjectType::model) {
    tree_->remove(object.part);
    models_[object.part] = ModelState();
    models_[object.part].object = kNone;
    free_models_.push_back(object.part);
  } else if (object.type == ObjectType::light) {
    lights_[object.part].object = kNone;
    lights_[object.part].shown = false;
    free_lights_.push_back(object.part);
  } else if (object.type == ObjectType::camera) {
    free_cameras_.push_back(object.part);
  }
  const std::uint32_t generation = object.generation + 1;
  object = Object();
  object.generation = generation;
  free_.push_back(place);
  --count_;
}

void Scene::remove(ObjectId id) {
  object(id);
  std::vector<std::uint32_t> doomed;
  for (std::uint32_t i = id.place; i != kNone; i = next_in_tree(i, id.place)) doomed.push_back(i);
  // Objects that were moved by an animator above them are forgotten with it or found anew.
  unlink(id.place);
  for (const std::uint32_t place : doomed) destroy(place);
  const auto dead = std::stable_partition(animators_.begin(), animators_.end(), [&](const Animator& a) { return objects_[a.object].alive; });
  for (auto i = dead; i != animators_.end(); ++i) release(*i);
  animators_.erase(dead, animators_.end());
  structure_changed();
}

void Scene::set_name(ObjectId id, const std::string& name) {
  object(id).name = name;
  structure_changed();
}

// Notes that the place of an object is old, and with it the places of all objects below. Objects below an old one are old already.
void Scene::mark(std::uint32_t place, std::vector<std::uint32_t>& queue) const {
  if (objects_[place].queued == 0) {
    objects_[place].queued = 1;
    queue.push_back(place);
  }
  if (objects_[place].dirty) return;
  std::uint32_t i = place;
  while (true) {
    const bool deeper = !objects_[i].dirty && objects_[i].first_child != kNone;
    objects_[i].dirty = true;
    if (deeper) {
      i = objects_[i].first_child;
      continue;
    }
    while (i != place && objects_[i].next == kNone) i = objects_[i].parent;
    if (i == place) return;
    i = objects_[i].next;
  }
}

void Scene::mark_model(std::uint32_t part) const {
  if (models_[part].changed) return;
  models_[part].changed = true;
  changed_models_.push_back(part);
}

void Scene::mark_pose(std::uint32_t part) const {
  if (models_[part].pose_stale) return;
  models_[part].pose_stale = true;
  stale_poses_.push_back(part);
}

void Scene::set_placement(ObjectId id, const Placement& placement) {
  Object& changed = object(id);
  require(finite(placement), "a place with numbers that are not finite");
  const Quat& q = placement.rotation;
  require(q.w != 0 || q.x != 0 || q.y != 0 || q.z != 0, "a rotation of length 0");
  // A rotation that has length 1 already keeps its bits, so that a saved scene is loaded unchanged.
  changed.own = {placement.position, std::abs(dot(q, q) - 1) < 1e-6F ? q : normalize(q), placement.scale};
  ++revision_;
  if (changed.animated) movement_stale_ = true;
  mark(id.place);
}

void Scene::set_position(ObjectId id, const Vec3& position) {
  Placement placement = object(id).own;
  placement.position = position;
  set_placement(id, placement);
}
void Scene::set_rotation(ObjectId id, const Quat& rotation) {
  Placement placement = object(id).own;
  placement.rotation = rotation;
  set_placement(id, placement);
}
void Scene::set_scale(ObjectId id, const Vec3& scale) {
  Placement placement = object(id).own;
  placement.scale = scale;
  set_placement(id, placement);
}

Affine Scene::world(ObjectId id) const {
  object(id);
  move_objects();
  update_poses();
  clean(id.place);
  return objects_[id.place].world;
}

bool Scene::shown(ObjectId id) const {
  world(id);
  return objects_[id.place].shown;
}

ObjectId Scene::parent(ObjectId id) const {
  const std::uint32_t place = object(id).parent;
  return place == kNone ? ObjectId{} : id_of(place);
}

void Scene::set_parent(ObjectId id, ObjectId parent, Keep keep, const std::string& bone) {
  object(id);
  if (parent) object(parent);
  for (std::uint32_t i = parent ? parent.place : kNone; i != kNone; i = objects_[i].parent) {
    if (i == id.place) throw Error("'" + objects_[i].name + "' cannot be put below itself");
  }
  if (!bone.empty()) {
    const bool known = parent && objects_[parent.place].type == ObjectType::model && models_[objects_[parent.place].part].mesh->bone(bone) >= 0;
    if (!known) throw Error("the new parent has no bone '" + bone + "'");
  }
  Placement place = objects_[id.place].own;
  if (keep == Keep::world) {
    const Affine before = world(id);
    Affine above;
    if (parent) {
      above = world(parent);
      if (!bone.empty()) {
        const ModelState& state = models_[objects_[parent.place].part];
        above = above * state.bones[static_cast<std::size_t>(state.mesh->bone(bone))];
      }
    }
    Affine inverse;
    require(invert(above, &inverse), "a place in the world cannot be kept below a parent with a scale of 0");
    place = decompose(inverse * before);
    require(finite(place), "a place with numbers that are not finite");
  }
  mark(id.place);
  unlink(id.place);
  link(id.place, parent ? parent.place : kNone);
  objects_[id.place].bone = bone;
  objects_[id.place].own = place;
  structure_changed();
}

std::vector<ObjectId> Scene::children(ObjectId id) const {
  std::vector<ObjectId> result;
  for (std::uint32_t i = id ? object(id).first_child : first_root_; i != kNone; i = objects_[i].next) result.push_back(id_of(i));
  return result;
}

std::vector<ObjectId> Scene::all() const {
  std::vector<ObjectId> result;
  result.reserve(count_);
  for (std::uint32_t i = first_root_; i != kNone; i = next_in_tree(i, kNone)) result.push_back(id_of(i));
  return result;
}

std::vector<ObjectId> Scene::find(const Search& search) const {
  std::vector<ObjectId> result;
  const std::uint32_t root = search.below ? (object(search.below), search.below.place) : kNone;
  std::uint32_t i = root == kNone ? first_root_ : objects_[root].first_child;
  while (i != kNone) {
    const Object& o = objects_[i];
    if ((!search.name || o.name == *search.name) && (!search.type || o.type == *search.type) && (search.layers >> o.layer & 1U) != 0) result.push_back(id_of(i));
    i = search.direct ? o.next : next_in_tree(i, root);
  }
  return result;
}

ObjectId Scene::find(std::string_view name) const {
  for (std::uint32_t i = first_root_; i != kNone; i = next_in_tree(i, kNone)) {
    if (objects_[i].name == name) return id_of(i);
  }
  return {};
}

void Scene::set_layer(ObjectId id, int layer) {
  Object& changed = object(id);
  require(layer >= 0 && layer < kLayers, "a layer must be from 0 to 31");
  changed.layer = static_cast<std::uint8_t>(layer);
  ++revision_;
  if (changed.type == ObjectType::model) mark_model(changed.part);
  if (changed.type == ObjectType::light) lights_[changed.part].revision = revision_;
}

void Scene::set_visible(ObjectId id, bool visible) {
  Object& changed = object(id);
  if (changed.visible == visible) return;
  changed.visible = visible;
  ++revision_;
  mark(id.place);
}

const Model& Scene::model(ObjectId id) const {
  const Object& o = object(id);
  require(o.type == ObjectType::model, "this object is no model");
  return models_[o.part].model;
}

void Scene::set_model(ObjectId id, const Model& model) {
  const Object& o = object(id);
  require(o.type == ObjectType::model, "this object is no model");
  check(model);
  ModelState& state = models_[o.part];
  ++revision_;
  if (state.model.mesh != model.mesh) {
    const MeshEntry& entry = meshes_.slots[model.mesh.place].entry;
    state.mesh = entry.mesh;
    state.mesh_revision = entry.revision;
    mark_pose(o.part);
    structure_changed();
  }
  state.model = model;
  mark_model(o.part);
}

const Light& Scene::light(ObjectId id) const {
  const Object& o = object(id);
  require(o.type == ObjectType::light, "this object is no light");
  return lights_[o.part].light;
}

void Scene::set_light(ObjectId id, const Light& light) {
  const Object& o = object(id);
  require(o.type == ObjectType::light, "this object is no light");
  check_light(light);
  lights_[o.part].light = light;
  lights_[o.part].revision = ++revision_;
}

const Camera& Scene::camera(ObjectId id) const {
  const Object& o = object(id);
  require(o.type == ObjectType::camera, "this object is no camera");
  return cameras_[o.part];
}

void Scene::set_camera(ObjectId id, const Camera& camera) {
  const Object& o = object(id);
  require(o.type == ObjectType::camera, "this object is no camera");
  check_camera(camera);
  cameras_[o.part] = camera;
  ++revision_;
}

void Scene::set_view(ObjectId id) {
  if (id) camera(id);
  view_ = id;
  ++revision_;
}

void Scene::set_ambient(const Vec3& value) {
  require(color(value), "the ambient light must be finite and not negative");
  ambient_ = value;
  ++revision_;
}
void Scene::set_background(const Vec3& value) {
  require(color(value), "the background must be finite and not negative");
  background_ = value;
  ++revision_;
}
void Scene::set_fog(const Fog& fog) {
  require(color(fog.color), "the colour of the fog must be finite and not negative");
  require(std::isfinite(fog.start) && std::isfinite(fog.end) && fog.start >= 0 && fog.start < fog.end, "the fog must start before it ends");
  fog_ = fog;
  ++revision_;
}
void Scene::set_limits(const Box& limits) {
  require(limits.empty() || (finite(limits.low) && finite(limits.high)), "the limits must be finite");
  limits_ = limits.empty() ? Box() : limits;
  ++revision_;
}

// --- Movement

const std::vector<Player>& Scene::players(ObjectId id) const {
  static const std::vector<Player> none;
  const Object& o = object(id);
  return o.players ? *o.players : none;
}

void Scene::set_players(ObjectId id, std::vector<Player> players) {
  Object& o = object(id);
  for (const Player& player : players) {
    animation(player.animation);
    require(std::isfinite(player.time), "the time of an animation must be finite");
    require(share(player.weight), "the weight of an animation must be from 0 to 1");
    require(std::isfinite(player.speed), "the speed of an animation must be finite");
    for (const auto& [bone, weight] : player.weights) require(share(weight), "the weight of a bone must be from 0 to 1");
  }
  ++revision_;
  // Only objects with players have an animator, so a new one needs no search: many objects can get players one after the other.
  const auto known = o.players ? std::find_if(animators_.begin(), animators_.end(), [&](const Animator& a) { return a.object == id.place; }) : animators_.end();
  if (players.empty()) {
    if (known != animators_.end()) {
      release(*known);
      animators_.erase(known);
    }
    o.players.reset();
  } else {
    if (known == animators_.end()) animators_.push_back({id.place, {}, {}});
    o.players = std::make_unique<std::vector<Player>>(std::move(players));
  }
  if (o.type == ObjectType::model) {
    models_[o.part].matches.clear();
    mark_pose(o.part);
    mark_model(o.part);
  }
  structure_changed();
}

// Gives the objects that an animator has moved back to their own places. One of them can have left it by a change of the tree.
void Scene::release(Animator& animator) {
  for (const std::uint32_t moved : animator.moved) {
    if (!objects_[moved].animated) continue;
    objects_[moved].animated = false;
    mark(moved);
    movement_stale_ = true;  // another animator can have a claim on it
  }
  animator.moved.clear();
}

void Scene::advance(double seconds) {
  require(std::isfinite(seconds), "a time that is not finite");
  if (seconds == 0 || animators_.empty()) return;
  ++revision_;
  struct Ended {
    ObjectId object;
    AnimationId animation;
  };
  std::vector<Ended> ended;
  for (std::size_t a = 0; a < animators_.size(); ++a) {
    if (a + 2 * kAhead < animators_.size()) fetch_early(&objects_[animators_[a + 2 * kAhead].object].players);
    if (a + kAhead < animators_.size()) fetch_early(objects_[animators_[a + kAhead].object].players->data());
    const Animator& animator = animators_[a];
    const Object& o = objects_[animator.object];
    bool moves = false;
    for (Player& player : *o.players) {
      if (!player.running || player.speed == 0) continue;
      moves = true;
      const double before = player.time;
      const double after = before + seconds * player.speed;
      const double length = animations_.slots[player.animation.place].entry.animation->length;
      if (player.loops || length == 0) {
        player.time = after;
        continue;
      }
      player.time = std::clamp(after, 0.0, length);
      if ((before < length && after >= length) || (before > 0 && after <= 0)) ended.push_back({id_of(animator.object), player.animation});
    }
    if (!moves) continue;
    movement_stale_ = true;
    if (o.type == ObjectType::model && models_[o.part].mesh->has_bones()) mark_pose(o.part);
  }
  if (!on_end) return;
  const auto call = on_end;  // the function may be replaced from inside
  for (const Ended& end : ended) {
    if (exists(end.object)) call(end.object, end.animation);
  }
}

// Finds the objects behind the names of all tracks.
void Scene::find_targets() const {
  if (targets_known_) return;
  targets_known_ = true;
  std::unordered_set<std::uint32_t> roots;
  if (animators_.size() > 1) {
    roots.reserve(animators_.size());
    for (const Animator& animator : animators_) roots.insert(animator.object);
  }
  apart_ = true;
  for (Animator& animator : animators_) {
    const Object& o = objects_[animator.object];
    for (std::uint32_t i = o.parent; apart_ && !roots.empty() && i != kNone; i = objects_[i].parent) apart_ = roots.count(i) == 0;
    const bool bones = o.type == ObjectType::model && models_[o.part].mesh->has_bones();
    animator.targets.resize(o.players->size());
    for (std::size_t p = 0; p < o.players->size(); ++p) {
      const Animation& animation = *animations_.slots[(*o.players)[p].animation.place].entry.animation;
      std::vector<std::uint32_t>& targets = animator.targets[p];
      targets.assign(animation.tracks.size(), kNone);
      for (std::size_t t = 0; t < targets.size(); ++t) {
        const std::string& name = animation.tracks[t].target;
        if (name.empty()) {
          targets[t] = animator.object;
        } else if (!bones) {
          for (std::uint32_t i = next_in_tree(animator.object, animator.object); i != kNone; i = next_in_tree(i, animator.object)) {
            if (objects_[i].name == name) {
              targets[t] = i;
              break;
            }
          }
        }
      }
    }
  }
}

// Gives the objects that animations move their places for the present time.
void Scene::move_objects() const {
  if (!movement_stale_) return;
  movement_stale_ = false;
  // After a change of the tree, objects that were moved before can be anywhere, so one thread does everything this time.
  const bool side_by_side = targets_known_ && pool_ != nullptr;
  find_targets();
  // Objects can lose their animator by a change of the tree or of the players. If no animator is below another one, each
  // touches only its own objects and can clear them itself.
  const bool own = side_by_side && apart_;
  const auto forget = [&](const Animator& animator) {
    for (const std::uint32_t moved : animator.moved) objects_[moved].animated = false;
  };
  if (!own) {
    for (const Animator& animator : animators_) forget(animator);
  }
  const auto run = [&](std::size_t begin, std::size_t end, std::vector<std::uint32_t>& queue) {
    std::vector<std::uint32_t> order;
    std::vector<std::uint32_t> before;
    for (std::size_t a = begin; a < end; ++a) {
      if (a + 3 * kAhead < end) fetch_early(&animators_[a + 3 * kAhead]);
      if (a + 2 * kAhead < end) fetch_early(&objects_[animators_[a + 2 * kAhead].object]);
      if (a + 2 * kAhead < end) fetch_early(&objects_[animators_[a + 2 * kAhead].object].players);
      if (a + kAhead < end) {
        fetch_early(objects_[animators_[a + kAhead].object].players->data());
        fetch_early(animators_[a + kAhead].targets.data());
        fetch_early(animators_[a + kAhead].moved.data());
      }
      Animator& animator = animators_[a];
      if (own) forget(animator);
      const std::vector<Player>& players = *objects_[animator.object].players;
      before.swap(animator.moved);
      animator.moved.clear();
      layer_order(players, order);
      for (const std::uint32_t p : order) {
        const Player& player = players[p];
        if (player.weight == 0) continue;
        const Animation& animation = *animations_.slots[player.animation.place].entry.animation;
        const float time = time_inside(player.time, animation.length, player.loops);
        for (std::size_t t = 0; t < animation.tracks.size(); ++t) {
          const std::uint32_t target = animator.targets[p][t];
          if (target == kNone) continue;
          Object& o = objects_[target];
          if (!o.animated) {
            o.animated = true;
            o.moved = o.own;
            animator.moved.push_back(target);
          }
          Placement place = o.moved;
          sample(animation.tracks[t], time, animation.length, player.loops, &place);
          o.moved = mix(o.moved, place, player.weight);
        }
      }
      for (const std::uint32_t moved : animator.moved) mark(moved, queue);
      for (const std::uint32_t moved : before) {
        if (objects_[moved].alive && !objects_[moved].animated) mark(moved, queue);
      }
    }
  };
  if (!side_by_side || !apart_) {
    run(0, animators_.size(), queue_);
    return;
  }
  // Animators that are not below each other touch different objects, so they can run side by side.
  constexpr std::size_t kGrain = 256;
  std::vector<std::vector<std::uint32_t>> queues(animators_.size() / kGrain + 1);
  // Each piece fills a list of its own stack: neighbours in `queues` share cache lines.
  each(animators_.size(), kGrain, [&](std::size_t begin, std::size_t end) {
    std::vector<std::uint32_t> queue;
    queue.reserve(end - begin);
    run(begin, end, queue);
    queues[begin / kGrain] = std::move(queue);
  });
  for (const auto& queue : queues) queue_.insert(queue_.end(), queue.begin(), queue.end());
}

void Scene::compute_pose(ModelState& state) const {
  const Mesh& mesh = *state.mesh;
  const std::size_t count = mesh.bones.size();
  state.pose.resize(count);
  state.bones.resize(count);
  if (count == 0) return;
  std::vector<Placement> places(count);
  for (std::size_t i = 0; i < count; ++i) places[i] = mesh.bones[i].rest;
  if (const auto& players = objects_[state.object].players) {
    std::vector<std::uint32_t> order;
    layer_order(*players, order);
    state.matches.resize(players->size());
    for (const std::uint32_t p : order) {
      const Player& player = (*players)[p];
      if (player.weight == 0) continue;
      const AnimationEntry& entry = animations_.slots[player.animation.place].entry;
      const Animation& animation = *entry.animation;
      ModelState::Match& match = state.matches[p];
      if (match.animation != entry.revision || match.mesh != state.mesh_revision) {
        match.animation = entry.revision;
        match.mesh = state.mesh_revision;
        match.bones.clear();
        for (const Track& track : animation.tracks) match.bones.push_back(track.target.empty() ? -1 : mesh.bone(track.target));
        match.weights.assign(count, player.start.empty() ? 1.0F : 0.0F);
        if (!player.start.empty()) {
          const int start = mesh.bone(player.start);
          for (std::size_t i = 0; i < count; ++i) {
            const int parent = mesh.bones[i].parent;
            if (static_cast<int>(i) == start || (parent >= 0 && match.weights[static_cast<std::size_t>(parent)] > 0)) match.weights[i] = 1;
          }
        }
        for (const auto& [bone, weight] : player.weights) {
          const int number = mesh.bone(bone);
          if (number >= 0) match.weights[static_cast<std::size_t>(number)] *= weight;
        }
      }
      const float time = time_inside(player.time, animation.length, player.loops);
      for (std::size_t t = 0; t < animation.tracks.size(); ++t) {
        if (match.bones[t] < 0) continue;
        const auto bone = static_cast<std::size_t>(match.bones[t]);
        const float weight = player.weight * match.weights[bone];
        if (weight == 0) continue;
        Placement place = places[bone];
        sample(animation.tracks[t], time, animation.length, player.loops, &place);
        places[bone] = mix(places[bone], place, weight);
      }
    }
  }
  for (std::size_t i = 0; i < count; ++i) {
    const Affine own(places[i]);
    const int parent = mesh.bones[i].parent;
    state.bones[i] = parent < 0 ? own : state.bones[static_cast<std::size_t>(parent)] * own;
    state.pose[i] = state.bones[i] * mesh.bones[i].to_bone;
  }
}

void Scene::update_poses() const {
  if (stale_poses_.empty()) return;
  // An object can have been removed since, and another one can be in its place; each is computed once.
  std::vector<std::uint32_t> work;
  for (const std::uint32_t part : stale_poses_) {
    ModelState& state = models_[part];
    if (state.object == kNone || !state.pose_stale) continue;
    state.pose_stale = false;
    work.push_back(part);
  }
  stale_poses_.clear();
  each(work.size(), 8, [&](std::size_t begin, std::size_t end) {
    for (std::size_t i = begin; i < end; ++i) compute_pose(models_[work[i]]);
  });
  for (const std::uint32_t part : work) {
    if (models_[part].mesh->has_bones()) mark_model(part);
    for (std::uint32_t child = objects_[models_[part].object].first_child; child != kNone; child = objects_[child].next) {
      if (!objects_[child].bone.empty()) mark(child);
    }
  }
}

// --- Places

// Needs the place of the parent.
void Scene::compute_place(std::uint32_t place) const {
  Object& o = objects_[place];
  const Affine own(o.animated ? o.moved : o.own);
  if (o.parent == kNone) {
    o.world = own;
    o.shown = o.visible;
  } else {
    const Object& parent = objects_[o.parent];
    const int bone = o.bone.empty() || parent.type != ObjectType::model ? -1 : models_[parent.part].mesh->bone(o.bone);
    o.world = bone < 0 ? parent.world * own : parent.world * models_[parent.part].bones[static_cast<std::size_t>(bone)] * own;
    o.shown = parent.shown && o.visible;
  }
  o.dirty = false;
}

// Brings one object and everything above it up to date. The objects below it stay marked, and the queue still leads to them.
void Scene::clean(std::uint32_t place) const {
  if (!objects_[place].dirty) return;
  std::vector<std::uint32_t> path;
  for (std::uint32_t i = place; i != kNone && objects_[i].dirty; i = objects_[i].parent) path.push_back(i);
  for (std::size_t i = path.size(); i > 0; --i) compute_place(path[i - 1]);
}

void Scene::update_places() const {
  if (queue_.empty()) return;
  // Only objects without another queued one above them: what is below comes along. So no object has two threads.
  std::vector<std::uint32_t> roots;
  roots.reserve(queue_.size());
  for (std::size_t q = 0; q < queue_.size(); ++q) {
    if (q + kAhead < queue_.size()) fetch_early(&objects_[queue_[q + kAhead]].parent);
    const std::uint32_t place = queue_[q];
    if (!objects_[place].alive || objects_[place].queued != 1) continue;
    std::uint32_t above = objects_[place].parent;
    while (above != kNone && objects_[above].queued == 0) above = objects_[above].parent;
    if (above != kNone) continue;
    objects_[place].queued = 2;  // taken, in case it stands in the queue twice
    roots.push_back(place);
  }
  constexpr std::size_t kGrain = 512;
  std::vector<std::vector<std::uint32_t>> changed(roots.size() / kGrain + 1);
  each(roots.size(), kGrain, [&](std::size_t begin, std::size_t end) {
    std::vector<std::uint32_t> list;
    list.reserve(end - begin);
    for (std::size_t r = begin; r < end; ++r) {
      if (r + kAhead < end) fetch_early(&objects_[roots[r + kAhead]]);
      for (std::uint32_t i = roots[r]; i != kNone; i = next_in_tree(i, roots[r])) {
        // An object that a question has cleaned before may have changed too, so all of them are reported.
        if (objects_[i].dirty) compute_place(i);
        if (objects_[i].type == ObjectType::model || objects_[i].type == ObjectType::light) list.push_back(i);
      }
    }
    changed[begin / kGrain] = std::move(list);
  });
  for (const std::uint32_t place : queue_) objects_[place].queued = 0;
  queue_.clear();
  for (const auto& list : changed) {
    for (const std::uint32_t place : list) {
      const Object& o = objects_[place];
      if (o.type == ObjectType::model) {
        mark_model(o.part);
      } else {
        lights_[o.part].revision = revision_;
        lights_[o.part].shown = o.shown && finite(o.world);
      }
    }
  }
}

void Scene::update_boxes() const {
  if (changed_models_.empty()) return;
  std::vector<std::uint32_t> work;
  work.reserve(changed_models_.size());
  for (const std::uint32_t part : changed_models_) {
    if (models_[part].object == kNone || !models_[part].changed) continue;
    models_[part].changed = false;
    work.push_back(part);
  }
  changed_models_.clear();
  each(work.size(), 64, [&](std::size_t begin, std::size_t end) {
    for (std::size_t i = begin; i < end; ++i) {
      if (i + 2 * kAhead < end) fetch_early(&models_[work[i + 2 * kAhead]]);
      if (i + kAhead < end) fetch_early(&objects_[models_[work[i + kAhead]].object].world);
      ModelState& state = models_[work[i]];
      const Object& o = objects_[state.object];
      state.revision = revision_;
      state.box = Box();
      // A body that a scale of 0 has made flat is not drawn.
      if (!o.shown || !finite(o.world) || o.world.determinant() == 0) continue;
      if (state.mesh->has_bones()) {
        const std::vector<Box>& boxes = state.mesh->bone_boxes();
        for (std::size_t b = 0; b < boxes.size(); ++b) state.box.add(transform(o.world * state.bones[b], boxes[b]));
      } else {
        state.box = transform(o.world, state.mesh->box());
      }
      if (!state.box.empty() && !(finite(state.box.low) && finite(state.box.high))) state.box = Box();
    }
  });
  for (const std::uint32_t part : work) tree_->set(part, models_[part].box);
}

void Scene::settle() const {
  move_objects();
  update_poses();
  update_places();
  update_boxes();
  tree_->refresh();
}

// --- Questions

const std::vector<Affine>& Scene::pose(ObjectId id) const {
  model(id);
  update_poses();
  return models_[objects_[id.place].part].pose;
}

Box Scene::box(ObjectId id) const {
  model(id);
  settle();
  return models_[objects_[id.place].part].box;
}

Box Scene::box() const {
  settle();
  Box result;
  for (const ModelState& state : models_) {
    if (state.object != kNone) result.add(state.box);
  }
  return result;
}

std::vector<ObjectId> Scene::seen(const ViewVolume& volume, std::uint32_t layers) const {
  settle();
  std::vector<std::uint32_t> places;
  tree_->visit([&](const Box& box) { return volume.may_see(box); },
               [&](std::uint32_t part) {
                 const std::uint32_t place = models_[part].object;
                 if ((layers >> objects_[place].layer & 1U) != 0) places.push_back(place);
               });
  std::sort(places.begin(), places.end());
  std::vector<ObjectId> result;
  result.reserve(places.size());
  for (const std::uint32_t place : places) result.push_back(id_of(place));
  return result;
}

bool Scene::hit_model(const ModelState& state, const Ray& ray, float longest, Hit* hit) const {
  const Affine& world = objects_[state.object].world;
  const Mesh& mesh = *state.mesh;
  std::array<Vec3, 3> corners;
  float distance = 0;
  if (mesh.has_bones()) {
    // The skin changes with every pose, so there is no index for it.
    std::vector<Vec3> skin(mesh.vertices.size());
    std::vector<Affine> bones(state.pose.size());
    for (std::size_t i = 0; i < bones.size(); ++i) bones[i] = world * state.pose[i];
    for (std::size_t i = 0; i < skin.size(); ++i) {
      const Vertex& vertex = mesh.vertices[i];
      for (std::size_t k = 0; k < 4; ++k) {
        if (vertex.weights[k] != 0) skin[i] += bones[vertex.bones[k]].point(vertex.position) * (static_cast<float>(vertex.weights[k]) / 65535.0F);
      }
    }
    bool found = false;
    for (const Part& part : mesh.details[0].parts) {
      for (std::uint32_t i = part.first; i < part.first + part.count; i += 3) {
        const std::array<Vec3, 3> t{skin[mesh.indices[i]], skin[mesh.indices[i + 1]], skin[mesh.indices[i + 2]]};
        float at = 0;
        if (!hit_triangle(ray, t[0], t[1], t[2], found ? distance : longest, &at) || (found && at >= distance)) continue;
        found = true;
        distance = at;
        corners = t;
      }
    }
    if (!found) return false;
  } else {
    Affine inverse;
    if (!invert(world, &inverse)) return false;
    // The direction keeps its length relative to the object, so distances along the ray are the same on both sides.
    const Ray inside{inverse.point(ray.origin), inverse.vector(ray.direction)};
    TriangleHit triangle{};
    if (inside.direction == Vec3{} || !mesh.hit(inside, longest, &triangle)) return false;
    distance = triangle.distance;
    for (std::uint32_t k = 0; k < 3; ++k) corners[k] = world.point(mesh.vertices[mesh.indices[triangle.triangle + k]].position);
  }
  hit->object = id_of(state.object);
  hit->distance = distance;
  hit->position = ray.origin + ray.direction * distance;
  const Vec3 normal = normalize(cross(corners[1] - corners[0], corners[2] - corners[0]));
  hit->normal = world.determinant() < 0 ? -normal : normal;
  return true;
}

std::vector<Hit> Scene::hits(const Ray& ray, const RayOptions& options) const {
  require(finite(ray.origin) && finite(ray.direction) && ray.direction != Vec3{}, "a ray needs an origin and a direction");
  settle();
  const Ray unit{ray.origin, normalize(ray.direction)};
  std::vector<Hit> result;
  tree_->visit([&](const Box& box) { return may_hit(unit, box, options.longest); },
               [&](std::uint32_t part) {
                 const ModelState& state = models_[part];
                 Hit hit;
                 if ((options.layers >> objects_[state.object].layer & 1U) != 0 && hit_model(state, unit, options.longest, &hit)) result.push_back(hit);
               });
  std::sort(result.begin(), result.end(), [](const Hit& a, const Hit& b) { return a.distance != b.distance ? a.distance < b.distance : a.object.place < b.object.place; });
  return result;
}

std::optional<Hit> Scene::nearest(const Ray& ray, const RayOptions& options) const {
  require(finite(ray.origin) && finite(ray.direction) && ray.direction != Vec3{}, "a ray needs an origin and a direction");
  settle();
  const Ray unit{ray.origin, normalize(ray.direction)};
  std::optional<Hit> best;
  float longest = options.longest;
  tree_->visit([&](const Box& box) { return may_hit(unit, box, longest); },
               [&](std::uint32_t part) {
                 const ModelState& state = models_[part];
                 Hit hit;
                 if ((options.layers >> objects_[state.object].layer & 1U) == 0 || !hit_model(state, unit, longest, &hit)) return;
                 if (best && hit.distance == best->distance && hit.object.place > best->object.place) return;
                 best = hit;
                 longest = hit.distance;
               });
  return best;
}

std::size_t Scene::memory() const {
  std::size_t sum = objects_.capacity() * sizeof(Object) + models_.capacity() * sizeof(ModelState) + lights_.capacity() * sizeof(LightState);
  for (const Object& o : objects_) sum += o.name.capacity() > 15 ? o.name.capacity() : 0;
  for (const ModelState& state : models_) sum += state.model.materials.capacity() * sizeof(MaterialId) + (state.pose.capacity() + state.bones.capacity()) * sizeof(Affine);
  return sum;
}

}  // namespace lanthorn
