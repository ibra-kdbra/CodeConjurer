// A scene: a tree of objects, and the meshes, materials and animations that they use.
//
// Every change is visible to the next question at once. A scene may be used by one thread at a time; questions count as use, because
// they bring the scene up to date.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "lanthorn/animation.h"
#include "lanthorn/error.h"
#include "lanthorn/math.h"
#include "lanthorn/mesh.h"
#include "lanthorn/picture.h"

namespace lanthorn {

class Pool;
class BoxTree;

// Names one thing in a scene. After its removal an Id never names anything else.
template <typename Tag>
struct Id {
  std::uint32_t place = 0xFFFFFFFF;
  std::uint32_t generation = 0;
  explicit operator bool() const { return place != 0xFFFFFFFF; }
  friend bool operator==(Id a, Id b) { return a.place == b.place && a.generation == b.generation; }
  friend bool operator!=(Id a, Id b) { return !(a == b); }
};
using ObjectId = Id<struct ObjectTag>;
using MeshId = Id<struct MeshTag>;
using MaterialId = Id<struct MaterialTag>;
using AnimationId = Id<struct AnimationTag>;

enum class ObjectType { group, model, light, camera };
const char* name_of(ObjectType type);

constexpr int kLayers = 32;
constexpr std::uint32_t kAllLayers = 0xFFFFFFFF;

enum class Blend { replace, alpha, add, multiply };
enum class Sides { front, back, both };

// Where the pixels of a surface come from: nowhere, a file or a pattern.
using PictureSource = std::variant<std::monostate, std::string, Pattern>;

struct Material {
  Vec3 color{1, 1, 1};
  float alpha = 1;
  Vec3 specular;          // strength for each colour
  float shininess = 16;   // 0 or more
  Vec3 glow;              // light that the surface sends out itself
  PictureSource picture;  // multiplied with the colour
  PictureSource normals;  // a normal map
  Vec2 repeat{1, 1};      // of both pictures
  Blend blend = Blend::replace;
  Sides sides = Sides::front;
  bool depth_test = true;
  bool depth_write = true;   // only for materials that replace; mixed ones never write
  float depth_offset = 0;    // moves the surface away from the viewer, or nearer if negative; in steps of the depth buffer
  bool lit = true;           // false shows the plain colour
  friend bool operator==(const Material& a, const Material& b);
};

struct Model {
  MeshId mesh;
  // For each material of the mesh; missing ones and empty Ids take the material that belongs to the mesh.
  std::vector<MaterialId> materials;
  bool throws_shadow = true;
  float draw_distance = 0;  // from the camera to the box; 0 is without limit
  float fade = 0.2F;        // the last part of the distance over which the object fades out, 0 to 1
};

struct Light {
  enum class Kind { point, spot, directional };
  Kind kind = Kind::point;  // spot and directional lights shine along the z axis of their object
  Vec3 color{1, 1, 1};
  float specular = 1;
  float range = 10;         // point and spot
  float angle = 60;         // spot: the full angle, above 0, up to 179
  bool shadows = false;
  float bias = 1;           // pushes shadows away from the surfaces that throw them; in pixels of the shadow map
  int shadow_size = 0;      // pixels per side of a shadow map: 0 chooses by the size on the screen, else 64 to 2048
  float shadow_distance = 60;  // directional: shadows are drawn up to this distance from the camera
  float draw_distance = 0;  // from the camera to the light; 0 is without limit
  float fade = 0.2F;        // the last part of the distance over which light and shadow fade out, 0 to 1
};

struct Camera {
  float fov = 45;           // vertical, 1 to 170
  float near = 0.1F;        // also with parallel rays, where it may be negative
  float far = 1000;
  bool parallel = false;
  float height = 10;        // of the visible part with parallel rays
  bool flipped = false;     // turns the picture upside down
  std::uint32_t layers = kAllLayers;
};

// An animation that runs on an object. If the mesh of the object has bones, it moves the bones; otherwise it moves the object itself
// (tracks without a target) and the objects below it, found by name. Players with a higher layer lie above those with a lower one;
// within a layer the later one lies above. Each covers what lies below it by its weight.
struct Player {
  AnimationId animation;
  double time = 0;
  float weight = 1;   // 0 to 1
  int layer = 0;
  float speed = 1;    // negative runs backwards
  bool loops = true;
  bool running = true;
  std::string start;  // only this bone and those below it
  std::vector<std::pair<std::string, float>> weights;  // of single bones, multiplied with `weight`
};

struct Fog {
  bool on = false;
  Vec3 color{0.5F, 0.5F, 0.5F};
  float start = 10;
  float end = 100;
};

// What a mesh or an animation was made from, so that it can be written into a file.
struct FileSource {
  std::string path;
  std::string take;  // animations: which one of the file, or empty for the first
  friend bool operator==(const FileSource& a, const FileSource& b) { return a.path == b.path && a.take == b.take; }
};
using MeshSource = std::variant<std::monostate, FileSource, Shape>;
struct Movement {
  std::string kind;
  friend bool operator==(const Movement& a, const Movement& b) { return a.kind == b.kind; }
};
using AnimationSource = std::variant<std::monostate, FileSource, Movement>;

struct MeshEntry {
  std::string name;
  MeshSource source;
  std::shared_ptr<const Mesh> mesh;
  std::vector<Material> materials;  // one for each of mesh->materials
  std::uint64_t revision = 0;
};
struct MaterialEntry {
  std::string name;
  Material material;
  std::uint64_t revision = 0;
};
struct AnimationEntry {
  std::string name;
  AnimationSource source;
  std::shared_ptr<const Animation> animation;
  std::uint64_t revision = 0;
};

struct Hit {
  ObjectId object;
  float distance = 0;  // in units
  Vec3 position;
  Vec3 normal;         // of the triangle, away from the inside of the body
};
struct RayOptions {
  float longest = kInfinity;
  std::uint32_t layers = kAllLayers;
};

enum class Keep { world, relative };  // which place an object keeps when it gets another parent

class Scene {
 public:
  Scene();
  ~Scene();
  Scene(Scene&&) noexcept;
  Scene& operator=(Scene&&) noexcept;

  // --- What objects use. Names are unique within each kind and not empty.
  MeshId add_mesh(const std::string& name, std::shared_ptr<const Mesh> mesh, std::vector<Material> materials = {}, MeshSource source = {});
  MeshId add_shape(const std::string& name, const Shape& shape);
  MaterialId add_material(const std::string& name, const Material& material);
  AnimationId add_animation(const std::string& name, std::shared_ptr<const Animation> animation, AnimationSource source = {});
  // All users change over to the new content at once.
  void replace_mesh(MeshId id, std::shared_ptr<const Mesh> mesh, std::vector<Material> materials = {});
  void replace_animation(AnimationId id, std::shared_ptr<const Animation> animation);
  void set_material(MaterialId id, const Material& material);
  // Refused with Error while an object uses it.
  void remove(MeshId id);
  void remove(MaterialId id);
  void remove(AnimationId id);
  // Throw Error for an Id that names nothing any more.
  const MeshEntry& mesh(MeshId id) const;
  const MaterialEntry& material(MaterialId id) const;
  const AnimationEntry& animation(AnimationId id) const;
  std::vector<MeshId> meshes() const;
  std::vector<MaterialId> materials() const;
  std::vector<AnimationId> animations() const;
  MeshId find_mesh(std::string_view name) const;
  MaterialId find_material(std::string_view name) const;
  AnimationId find_animation(std::string_view name) const;

  // --- Objects. An empty Id as parent stands for the scene itself.
  ObjectId add_group(const std::string& name, ObjectId parent = {});
  ObjectId add_model(const std::string& name, const Model& model, ObjectId parent = {});
  ObjectId add_light(const std::string& name, const Light& light, ObjectId parent = {});
  ObjectId add_camera(const std::string& name, const Camera& camera, ObjectId parent = {});
  void remove(ObjectId id);  // with everything below it
  bool exists(ObjectId id) const;
  std::size_t size() const { return count_; }  // number of objects

  ObjectType type(ObjectId id) const { return object(id).type; }
  const std::string& name(ObjectId id) const { return object(id).name; }
  void set_name(ObjectId id, const std::string& name);

  const Placement& placement(ObjectId id) const { return object(id).own; }  // relative to the parent
  void set_placement(ObjectId id, const Placement& placement);
  void set_position(ObjectId id, const Vec3& position);
  void set_rotation(ObjectId id, const Quat& rotation);
  void set_scale(ObjectId id, const Vec3& scale);
  Affine world(ObjectId id) const;

  ObjectId parent(ObjectId id) const;
  const std::string& parent_bone(ObjectId id) const { return object(id).bone; }
  // Refused with Error if the new parent is the object itself or below it. With a bone, the object follows this bone of the parent.
  // A world place that needs a shear cannot be kept exactly; it gets the nearest placement.
  void set_parent(ObjectId id, ObjectId parent, Keep keep = Keep::relative, const std::string& bone = {});
  std::vector<ObjectId> children(ObjectId id = {}) const;  // directly below, in the order of their arrival
  std::vector<ObjectId> all() const;                       // parents before their children

  struct Search {
    std::optional<std::string> name;
    std::optional<ObjectType> type;
    std::uint32_t layers = kAllLayers;
    ObjectId below;       // empty: in the whole scene
    bool direct = false;  // only directly below
  };
  std::vector<ObjectId> find(const Search& search) const;
  ObjectId find(std::string_view name) const;  // the first one, or an empty Id

  int layer(ObjectId id) const { return object(id).layer; }
  void set_layer(ObjectId id, int layer);
  bool visible(ObjectId id) const { return object(id).visible; }
  void set_visible(ObjectId id, bool visible);  // hides everything below it too
  bool shown(ObjectId id) const;                // visible with all its parents

  const Model& model(ObjectId id) const;
  void set_model(ObjectId id, const Model& model);
  const Light& light(ObjectId id) const;
  void set_light(ObjectId id, const Light& light);
  const Camera& camera(ObjectId id) const;
  void set_camera(ObjectId id, const Camera& camera);

  // The camera that is used unless the caller names another one. Empty after its removal.
  ObjectId view() const { return exists(view_) ? view_ : ObjectId{}; }
  void set_view(ObjectId camera);

  // Folders in which the pictures of materials are looked for, the first one first.
  std::vector<std::string> folders;

  // --- Surroundings.
  const Vec3& ambient() const { return ambient_; }
  void set_ambient(const Vec3& color);
  const Vec3& background() const { return background_; }  // the fog covers it if there is any
  void set_background(const Vec3& color);
  const Fog& fog() const { return fog_; }
  void set_fog(const Fog& fog);
  // Where a visitor can go; an empty box is without limit.
  const Box& limits() const { return limits_; }
  void set_limits(const Box& limits);

  // --- Movement.
  const std::vector<Player>& players(ObjectId id) const;
  void set_players(ObjectId id, std::vector<Player> players);
  // Lets time pass, also backwards. Calls the function below for every player that does not loop and has reached its end by this.
  void advance(double seconds);
  std::function<void(ObjectId, AnimationId)> on_end;  // may change the scene in any way

  // --- Questions.
  // The nearest object that the ray meets, or all of them by distance, each with its nearest hit. Only visible models count, and both
  // sides of their triangles: from inside of a closed body the far side is hit.
  std::optional<Hit> nearest(const Ray& ray, const RayOptions& options = {}) const;
  std::vector<Hit> hits(const Ray& ray, const RayOptions& options = {}) const;
  // Visible models whose box may touch the volume, never one too few.
  std::vector<ObjectId> seen(const ViewVolume& volume, std::uint32_t layers = kAllLayers) const;
  Box box(ObjectId id) const;  // of a model, in the world
  Box box() const;             // of all visible models
  // From the mesh to the present pose, for each bone. Empty for a model without bones.
  const std::vector<Affine>& pose(ObjectId id) const;

  // Threads for work on many objects. Without a pool, everything runs on the calling thread. The results are the same.
  void use(Pool* pool) { pool_ = pool; }

  // Grows with every change.
  std::uint64_t revision() const { return revision_; }

  // --- For the planning of pictures. Everything here is up to date after settle().
  void settle() const;
  struct ModelState {
    Model model;
    std::uint32_t object = 0;
    std::shared_ptr<const Mesh> mesh;
    std::vector<Affine> pose;     // mesh to mesh, for each bone
    std::vector<Affine> bones;    // bone to mesh
    Box box;                      // in the world; empty if there is nothing to see
    std::uint64_t revision = 0;   // of everything that changes its looks or its shadow, but for materials
    std::uint64_t mesh_revision = 0;
    bool pose_stale = false;      // the pose does not fit the time
    bool changed = false;         // box and revision are old
    struct Match {
      std::uint64_t animation = 0;  // the revisions for which the rest was found
      std::uint64_t mesh = 0;
      std::vector<int> bones;     // for each track
      std::vector<float> weights;  // for each bone
    };
    std::vector<Match> matches;   // for each player
  };
  struct LightState {
    Light light;
    std::uint32_t object = 0;
    std::uint64_t revision = 0;
    bool shown = false;
  };
  const std::vector<ModelState>& model_states() const { return models_; }  // object is kNone in unused places
  const std::vector<LightState>& light_states() const { return lights_; }
  const BoxTree& model_tree() const { return *tree_; }
  const Affine& world_of(std::uint32_t object) const { return objects_[object].world; }
  int layer_of(std::uint32_t object) const { return objects_[object].layer; }
  ObjectId id_of(std::uint32_t object) const { return {object, objects_[object].generation}; }
  const MeshEntry& mesh_at(std::uint32_t place) const { return meshes_.slots[place].entry; }
  const MaterialEntry* material_at(MaterialId id) const;
  static constexpr std::uint32_t kNone = 0xFFFFFFFF;

  std::size_t memory() const;  // in bytes, without meshes

 private:
  struct Object {
    std::string name;
    std::string bone;    // of the parent that carries it
    Placement own;       // as set
    Placement moved;     // after animations; used if `animated`
    Affine world;
    std::uint32_t parent = kNone;
    std::uint32_t first_child = kNone;
    std::uint32_t last_child = kNone;
    std::uint32_t next = kNone;
    std::uint32_t previous = kNone;
    std::uint32_t generation = 0;
    std::uint32_t part = kNone;  // place in models_, lights_ or cameras_
    ObjectType type = ObjectType::group;
    std::uint8_t layer = 0;
    bool alive = false;
    bool visible = true;
    bool shown = true;   // up to date together with the world place
    bool dirty = false;  // the world place is not up to date; then it is not for all objects below either
    std::uint8_t queued = 0;
    bool animated = false;
    std::unique_ptr<std::vector<Player>> players;
  };
  template <typename Entry, typename Tag>
  struct Slot {
    Entry entry;
    std::uint32_t generation = 0;
    bool alive = false;
  };
  // Named entries. Names and free places are indexed: scenes may hold very many meshes and materials.
  template <typename Entry, typename Tag>
  struct Table {
    std::vector<Slot<Entry, Tag>> slots;
    std::unordered_map<std::string, std::uint32_t> names;
    std::set<std::uint32_t> unused;
  };
  using MeshSlots = Table<MeshEntry, MeshTag>;
  using MaterialSlots = Table<MaterialEntry, MaterialTag>;
  using AnimationSlots = Table<AnimationEntry, AnimationTag>;

  const Object& object(ObjectId id) const;
  Object& object(ObjectId id);
  // An object whose players move objects, and those objects for each player and track.
  struct Animator {
    std::uint32_t object;
    std::vector<std::vector<std::uint32_t>> targets;
    std::vector<std::uint32_t> moved;  // objects that got a place from it
  };
  std::uint32_t create(const std::string& name, ObjectType type, ObjectId parent);
  void link(std::uint32_t child, std::uint32_t parent);
  void unlink(std::uint32_t child);
  void destroy(std::uint32_t object);
  void release(Animator& animator);
  void check(const Model& model) const;
  void structure_changed();
  void mark(std::uint32_t object, std::vector<std::uint32_t>& queue) const;
  void mark(std::uint32_t object) const { mark(object, queue_); }
  void mark_model(std::uint32_t part) const;
  void mark_pose(std::uint32_t part) const;
  void find_targets() const;
  void move_objects() const;
  void update_poses() const;
  void compute_pose(ModelState& state) const;
  void compute_place(std::uint32_t object) const;
  void clean(std::uint32_t object) const;
  void update_places() const;
  void update_boxes() const;
  bool hit_model(const ModelState& state, const Ray& ray, float longest, Hit* hit) const;
  std::uint32_t next_in_tree(std::uint32_t object, std::uint32_t root) const;
  void each(std::size_t count, std::size_t grain, const std::function<void(std::size_t, std::size_t)>& work) const;

  // Bringing the scene up to date does not change it, so questions may do it.
  mutable std::vector<Object> objects_;
  std::vector<std::uint32_t> free_;
  std::uint32_t first_root_ = kNone;
  std::uint32_t last_root_ = kNone;
  std::size_t count_ = 0;
  mutable std::vector<ModelState> models_;
  std::vector<std::uint32_t> free_models_;
  mutable std::vector<LightState> lights_;
  std::vector<std::uint32_t> free_lights_;
  std::vector<Camera> cameras_;
  std::vector<std::uint32_t> free_cameras_;
  MeshSlots meshes_;
  MaterialSlots materials_;
  AnimationSlots animations_;
  ObjectId view_;
  Vec3 ambient_{0.1F, 0.1F, 0.1F};
  Vec3 background_;
  Fog fog_;
  Box limits_;
  Pool* pool_ = nullptr;
  mutable std::unique_ptr<BoxTree> tree_;
  mutable std::vector<std::uint32_t> queue_;           // objects whose places, with all below them, may be old
  mutable std::vector<std::uint32_t> stale_poses_;     // places in models_
  mutable std::vector<std::uint32_t> changed_models_;  // places in models_
  mutable std::vector<Animator> animators_;
  mutable bool targets_known_ = true;
  mutable bool apart_ = true;            // no animator is below another one
  mutable bool movement_stale_ = false;  // places from animations do not fit the time
  std::uint64_t revision_ = 1;
};

}  // namespace lanthorn
