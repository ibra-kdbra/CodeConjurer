#include "lanthorn/scene_file.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <map>

#include "bytes.h"
#include "json.h"
#include "lanthorn/files.h"

namespace lanthorn {
namespace {

using json::Type;
using json::Value;

constexpr const char* kFormat = "lanthorn-scene";
constexpr char kMark[4] = {'L', 'N', 'T', 'B'};

std::uint32_t checksum(std::string_view bytes) {  // CRC-32 as in PNG and zip
  std::uint32_t crc = 0xFFFFFFFFU;
  for (const char c : bytes) {
    crc ^= static_cast<std::uint8_t>(c);
    for (int i = 0; i < 8; ++i) crc = (crc >> 1U) ^ (0xEDB88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}

// The number of single characters that turn one word into the other.
std::size_t distance(std::string_view a, std::string_view b) {
  std::vector<std::size_t> row(b.size() + 1);
  for (std::size_t j = 0; j <= b.size(); ++j) row[j] = j;
  for (std::size_t i = 1; i <= a.size(); ++i) {
    std::size_t corner = row[0];
    row[0] = i;
    for (std::size_t j = 1; j <= b.size(); ++j) {
      const std::size_t above = row[j];
      row[j] = std::min({above + 1, row[j - 1] + 1, corner + (a[i - 1] != b[j - 1] ? 1 : 0)});
      corner = above;
    }
  }
  return row.back();
}

class Loader {
 public:
  Loader(const std::string& name, const std::string& folder, const LoadOptions& options) : name_(name), options_(options) {
    finder_.add(folder);
    for (const std::string& data : options.data) finder_.add(data);
  }

  Scene load(const std::string& text) {
    const json::Document document(text, name_);
    const Value root = document.root();
    expect(root, Type::object, "the file");
    Value format, version;
    if (!root.find("format", &format) || !format.is(Type::string) || format.string() != kFormat) fail(root, std::string("\"format\" must be \"") + kFormat + "\"");
    if (!root.find("version", &version) || !version.is(Type::number) || version.number() != 1) fail(root, "\"version\" must be 1");
    known(root, "", {"format", "version", "camera", "ambient", "background", "fog", "limits", "materials", "meshes", "animations", "objects"});
    Value v;
    if (root.find("ambient", &v)) apply(v, [&] { scene_.set_ambient(vec3(v, "ambient")); });
    if (root.find("background", &v)) apply(v, [&] { scene_.set_background(vec3(v, "background")); });
    if (root.find("fog", &v)) {
      expect(v, Type::object, "fog");
      known(v, "fog", {"color", "start", "end"});
      Fog fog;
      fog.on = true;
      fog.color = member(v, "color", fog.color);
      fog.start = member(v, "start", fog.start);
      fog.end = member(v, "end", fog.end);
      apply(v, [&] { scene_.set_fog(fog); });
    }
    if (root.find("limits", &v)) {
      expect(v, Type::object, "limits");
      known(v, "limits", {"low", "high"});
      Box box;
      box.low = member(v, "low", Vec3{});
      box.high = member(v, "high", Vec3{});
      if (!(box.low.x <= box.high.x && box.low.y <= box.high.y && box.low.z <= box.high.z)) fail(v, "the low corner of the limits must not be above the high one");
      apply(v, [&] { scene_.set_limits(box); });
    }
    section(root, "materials", [&](const std::string& name, const Value& value) { apply(value, [&] { scene_.add_material(name, material(value, "materials." + name)); }); });
    section(root, "meshes", [&](const std::string& name, const Value& value) { apply(value, [&] { mesh(name, value, "meshes." + name); }); });
    section(root, "animations", [&](const std::string& name, const Value& value) { apply(value, [&] { animation(name, value, "animations." + name); }); });
    if (root.find("objects", &v)) {
      expect(v, Type::array, "objects");
      std::size_t i = 0;
      for (auto it = v.begin(); it != v.end(); ++it) object(*it, {}, "objects[" + std::to_string(i++) + "]");
    }
    if (root.find("camera", &v)) {
      expect(v, Type::object, "camera");
      known(v, "camera", {"position", "yaw", "pitch", "roll", "fov", "near", "far"});
      apply(v, [&] {
        const ObjectId id = scene_.add_camera("camera", camera(v));
        scene_.set_placement(id, placement(v));
        scene_.set_view(id);
      });
    }
    return std::move(scene_);
  }

 private:
  [[noreturn]] void fail(const Value& at, const std::string& what) const { throw FileError(name_ + ": " + at.where() + ": " + what); }
  void warn(const std::string& text) const {
    if (options_.report) options_.report(name_ + ": " + text);
  }
  // Errors of the scene get the place in the file.
  template <typename Work>
  void apply(const Value& at, const Work& work) const {
    try {
      work();
    } catch (const FileError&) {
      throw;
    } catch (const Error& error) {
      fail(at, error.what());
    }
  }
  void expect(const Value& value, Type type, const std::string& what) const {
    if (!value.is(type)) fail(value, what + " must be " + json::name_of(type) + ", not " + json::name_of(value.type()));
  }
  void known(const Value& object, const std::string& place, std::initializer_list<const char*> names) const {
    for (auto it = object.begin(); it != object.end(); ++it) {
      const std::string key = it.key();
      const char* best = nullptr;
      std::size_t nearest = 3;
      bool found = false;
      for (const char* name : names) {
        if (key == name) found = true;
        const std::size_t d = key.size() < 40 ? distance(key, name) : 99;
        if (d < nearest) nearest = d, best = name;
      }
      if (!found) warn((place.empty() ? key : place + "." + key) + ": unknown" + (best != nullptr ? std::string(", did you mean ") + best + "?" : std::string()));
    }
  }
  template <typename Work>
  void section(const Value& root, const char* key, const Work& work) const {
    Value v;
    if (!root.find(key, &v)) return;
    expect(v, Type::object, key);
    for (auto it = v.begin(); it != v.end(); ++it) work(it.key(), *it);
  }

  float real(const Value& v, const std::string& what) const {
    expect(v, Type::number, what);
    const auto result = static_cast<float>(v.number());
    if (!std::isfinite(result)) fail(v, what + " is too large");
    return result;
  }
  template <std::size_t N>
  std::array<float, N> reals(const Value& v, const std::string& what) const {
    expect(v, Type::array, what);
    if (v.size() != N) fail(v, what + " must have " + std::to_string(N) + " numbers");
    std::array<float, N> result{};
    std::size_t i = 0;
    for (auto it = v.begin(); it != v.end(); ++it) result[i++] = real(*it, what);
    return result;
  }
  Vec3 vec3(const Value& v, const std::string& what) const {
    const auto n = reals<3>(v, what);
    return {n[0], n[1], n[2]};
  }
  // The member of an object, or the fallback without one.
  float member(const Value& object, const char* key, float fallback) const {
    Value v;
    return object.find(key, &v) ? real(v, key) : fallback;
  }
  int member(const Value& object, const char* key, int fallback) const {
    Value v;
    if (!object.find(key, &v)) return fallback;
    expect(v, Type::number, key);
    if (!(std::abs(v.number()) <= 1e9) || v.number() != std::floor(v.number())) fail(v, std::string(key) + " must be a whole number");
    return static_cast<int>(v.number());
  }
  bool member(const Value& object, const char* key, bool fallback) const {
    Value v;
    if (!object.find(key, &v)) return fallback;
    expect(v, Type::boolean, key);
    return v.boolean();
  }
  Vec3 member(const Value& object, const char* key, const Vec3& fallback) const {
    Value v;
    return object.find(key, &v) ? vec3(v, key) : fallback;
  }
  std::string member(const Value& object, const char* key, const std::string& fallback) const {
    Value v;
    if (!object.find(key, &v)) return fallback;
    expect(v, Type::string, key);
    return v.string();
  }
  template <typename E>
  E choice(const Value& object, const char* key, E fallback, std::initializer_list<const char*> names) const {
    Value v;
    if (!object.find(key, &v)) return fallback;
    expect(v, Type::string, key);
    int i = 0;
    for (const char* name : names) {
      if (v.string() == name) return static_cast<E>(i);
      ++i;
    }
    fail(v, std::string(key) + ": there is no '" + v.string() + "'");
  }

  std::string locate(const Value& at, const std::string& file) const {
    std::string path;
    apply(at, [&] { path = finder_.find(file); });
    if (path.empty()) fail(at, "the file '" + file + "' is missing");
    return path;
  }

  PictureSource picture(const Value& v) const {
    expect(v, Type::object, "a picture");
    known(v, "picture", {"file", "pattern", "size", "seed"});
    Value file;
    if (v.find("file", &file)) {
      expect(file, Type::string, "file");
      try {
        read_picture(read_file(locate(file, file.string())), file.string());
      } catch (const FileError& error) {
        if (!options_.replace_missing) throw;
        warn(error.what());
        return Pattern{"checker", 64, 1};
      }
      return file.string();
    }
    Pattern pattern;
    pattern.kind = member(v, "pattern", pattern.kind);
    pattern.size = member(v, "size", pattern.size);
    pattern.seed = static_cast<std::uint32_t>(member(v, "seed", 1));
    const auto& kinds = pattern_kinds();
    if (std::find(kinds.begin(), kinds.end(), pattern.kind) == kinds.end()) fail(v, "there is no pattern '" + pattern.kind + "'");
    if (pattern.size < 1 || pattern.size > 2048) fail(v, "the size of a pattern must be from 1 to 2048");
    return pattern;
  }

  Material material(const Value& v, const std::string& place) const {
    expect(v, Type::object, place);
    known(v, place, {"color", "alpha", "specular", "shininess", "glow", "picture", "normals", "repeat", "blend", "sides", "depth_test", "depth_write", "depth_offset", "lit"});
    Material m;
    m.color = member(v, "color", m.color);
    m.alpha = member(v, "alpha", m.alpha);
    m.specular = member(v, "specular", m.specular);
    m.shininess = member(v, "shininess", m.shininess);
    m.glow = member(v, "glow", m.glow);
    Value x;
    if (v.find("picture", &x)) m.picture = picture(x);
    if (v.find("normals", &x)) m.normals = picture(x);
    if (v.find("repeat", &x)) {
      const auto r = reals<2>(x, "repeat");
      m.repeat = {r[0], r[1]};
    }
    m.blend = choice(v, "blend", m.blend, {"replace", "alpha", "add", "multiply"});
    m.sides = choice(v, "sides", m.sides, {"front", "back", "both"});
    m.depth_test = member(v, "depth_test", m.depth_test);
    m.depth_write = member(v, "depth_write", m.depth_write);
    m.depth_offset = member(v, "depth_offset", m.depth_offset);
    m.lit = member(v, "lit", m.lit);
    return m;
  }

  Shape shape(const Value& v) const {
    Shape s;
    s.kind = member(v, "shape", s.kind);
    s.size = member(v, "size", s.size);
    s.detail = member(v, "detail", s.detail);
    s.repeat = member(v, "repeat", s.repeat);
    s.seed = static_cast<std::uint32_t>(member(v, "seed", 1));
    return s;
  }

  // A mesh from a shape or from a model file.
  MeshId mesh(const std::string& name, const Value& v, const std::string& place) {
    expect(v, Type::object, place);
    known(v, place, {"shape", "size", "detail", "repeat", "seed", "file", "materials"});
    std::vector<Material> materials;
    Value x;
    if (v.find("materials", &x)) {
      expect(x, Type::array, "materials");
      for (auto it = x.begin(); it != x.end(); ++it) materials.push_back(material(*it, place + ".materials"));
    }
    MeshId id;
    Value file;
    if (!v.find("file", &file)) {
      id = scene_.add_shape(name, shape(v));
      if (!materials.empty()) scene_.replace_mesh(id, scene_.mesh(id).mesh, materials);
      return id;
    }
    expect(file, Type::string, "file");
    try {
      const std::string path = locate(file, file.string());
      const std::string inside = tidy_name(file.string());
      const std::size_t slash = inside.rfind('/');
      const std::string folder = slash == std::string::npos ? "" : inside.substr(0, slash + 1);
      const ModelFile model = read_model(
          read_file(path), file.string(),
          [&](const std::string& part) {
            const std::string found = finder_.find(folder + part);
            if (found.empty()) throw FileError(folder + part + ": the file is missing");
            return read_file(found);
          },
          options_.report);
      if (materials.empty()) {
        for (const ModelFile::Material& from : model.materials) {
          Material m;
          m.color = from.color;
          m.alpha = from.alpha;
          m.specular = from.specular;
          m.shininess = from.shininess;
          if (from.alpha < 1) m.blend = Blend::alpha;
          const auto source = [&](const std::string& part, PictureSource* out) {
            if (part.empty()) return;
            const std::string found = finder_.find(folder + part);
            if (found.empty()) {
              if (!options_.replace_missing) throw FileError(folder + part + ": the file is missing");
              warn(folder + part + ": the file is missing");
              *out = Pattern{"checker", 64, 1};
            } else {
              *out = folder + part;
            }
          };
          source(from.picture, &m.picture);
          source(from.normals, &m.normals);
          materials.push_back(m);
        }
      }
      return scene_.add_mesh(name, std::make_shared<const Mesh>(model.mesh), materials, FileSource{file.string(), ""});
    } catch (const FileError& error) {
      if (!options_.replace_missing) throw;
      warn(error.what());
      // The replacement keeps the name of the file, so that saving does not lose it.
      Material m;
      m.picture = Pattern{"checker", 64, 1};
      return scene_.add_mesh(name, std::make_shared<const Mesh>(make_shape({})), {m}, FileSource{file.string(), ""});
    }
  }

  void animation(const std::string& name, const Value& v, const std::string& place) {
    expect(v, Type::object, place);
    known(v, place, {"movement", "file", "take"});
    Value file;
    if (v.find("file", &file)) {
      expect(file, Type::string, "file");
      const std::string take = member(v, "take", std::string());
      try {
        const std::string path = locate(file, file.string());
        const std::vector<Animation> all = read_animations(read_file(path), file.string(), [](const std::string&) { return std::string(); });
        for (const Animation& a : all) {
          if (take.empty() || a.name == take) {
            scene_.add_animation(name, std::make_shared<const Animation>(a), FileSource{file.string(), take});
            return;
          }
        }
        throw FileError(file.string() + ": there is no animation '" + take + "'");
      } catch (const FileError& error) {
        if (!options_.replace_missing) throw;
        warn(error.what());
        scene_.add_animation(name, std::make_shared<const Animation>(), FileSource{file.string(), take});
      }
      return;
    }
    const std::string kind = member(v, "movement", std::string());
    scene_.add_animation(name, std::make_shared<const Animation>(make_movement(kind)), Movement{kind});
  }

  Placement placement(const Value& v) const {
    Placement p;
    p.position = member(v, "position", p.position);
    p.scale = member(v, "scale", p.scale);
    Value x;
    if (v.find("rotation", &x)) {
      const auto n = reals<4>(x, "rotation");
      p.rotation = {n[0], n[1], n[2], n[3]};
    } else if (v.find("angles", &x)) {
      const Vec3 a = vec3(x, "angles");
      p.rotation = Quat::angles(a.x, a.y, a.z);
    } else if (v.find("yaw", &x) || v.find("pitch", &x) || v.find("roll", &x)) {
      p.rotation = Quat::angles(member(v, "yaw", 0.0F), member(v, "pitch", 0.0F), member(v, "roll", 0.0F));
    }
    return p;
  }

  Camera camera(const Value& v) const {
    Camera c;
    c.fov = member(v, "fov", c.fov);
    c.near = member(v, "near", c.near);
    c.far = member(v, "far", c.far);
    c.parallel = member(v, "parallel", c.parallel);
    c.height = member(v, "height", c.height);
    c.flipped = member(v, "flipped", c.flipped);
    c.layers = mask(v, "layers", c.layers);
    return c;
  }
  std::uint32_t mask(const Value& object, const char* key, std::uint32_t fallback) const {
    Value v;
    if (!object.find(key, &v)) return fallback;
    expect(v, Type::number, key);
    const double n = v.number();
    if (!(n >= 0 && n <= 4294967295.0) || n != std::floor(n)) fail(v, std::string(key) + " must be a mask of 32 bits");
    return static_cast<std::uint32_t>(n);
  }

  void object(const Value& v, ObjectId parent, const std::string& place) {
    expect(v, Type::object, place);
    const std::string type = member(v, "type", std::string());
    if (!type.empty() && type != "group" && type != "model" && type != "light" && type != "camera") {
      warn(place + ": objects of the type '" + type + "' are unknown and left out, with their children");
      return;
    }
    known(v, place, {"name", "type", "position", "rotation", "angles", "scale", "layer", "visible", "bone", "children", "static", "mesh", "material", "materials", "shadows",
                     "draw_distance", "fade", "light", "color", "specular", "range", "angle", "bias", "shadow_size", "shadow_distance", "camera", "fov", "near", "far",
                     "parallel", "height", "flipped", "layers", "view", "animations"});
    const std::string name = member(v, "name", std::string());
    Value x;
    ObjectId id;
    apply(v, [&] {
      if (v.find("mesh", &x)) {
        Model model;
        if (x.is(Type::string)) {
          model.mesh = scene_.find_mesh(x.string());
          if (!model.mesh) fail(x, "there is no mesh '" + x.string() + "'");
        } else {
          std::string fresh;
          do fresh = "mesh " + std::to_string(++made_);
          while (scene_.find_mesh(fresh));
          model.mesh = mesh(fresh, x, place + ".mesh");
        }
        const auto find_material = [&](const Value& value) {
          if (value.is(Type::null)) return MaterialId{};
          expect(value, Type::string, "material");
          const MaterialId found = scene_.find_material(value.string());
          if (!found) fail(value, "there is no material '" + value.string() + "'");
          return found;
        };
        Value m;
        if (v.find("material", &m)) model.materials.assign(scene_.mesh(model.mesh).materials.size(), find_material(m));
        if (v.find("materials", &m)) {
          expect(m, Type::array, "materials");
          model.materials.clear();
          for (auto it = m.begin(); it != m.end(); ++it) model.materials.push_back(find_material(*it));
        }
        model.throws_shadow = member(v, "shadows", model.throws_shadow);
        model.draw_distance = member(v, "draw_distance", model.draw_distance);
        model.fade = member(v, "fade", model.fade);
        id = scene_.add_model(name, model, parent);
      } else if (v.find("light", &x)) {
        Light light;
        light.kind = choice(v, "light", light.kind, {"point", "spot", "directional"});
        light.color = member(v, "color", light.color);
        light.specular = member(v, "specular", light.specular);
        light.range = member(v, "range", light.range);
        light.angle = member(v, "angle", light.angle);
        light.shadows = member(v, "shadows", light.shadows);
        light.bias = member(v, "bias", light.bias);
        light.shadow_size = member(v, "shadow_size", light.shadow_size);
        light.shadow_distance = member(v, "shadow_distance", light.shadow_distance);
        light.draw_distance = member(v, "draw_distance", light.draw_distance);
        light.fade = member(v, "fade", light.fade);
        id = scene_.add_light(name, light, parent);
      } else if (type == "camera" || v.find("camera", &x)) {
        id = scene_.add_camera(name, camera(v), parent);
        if (member(v, "view", false)) scene_.set_view(id);
      } else {
        id = scene_.add_group(name, parent);
      }
      scene_.set_placement(id, placement(v));
      scene_.set_layer(id, member(v, "layer", 0));
      scene_.set_visible(id, member(v, "visible", true));
      const std::string bone = member(v, "bone", std::string());
      if (!bone.empty()) scene_.set_parent(id, parent, Keep::relative, bone);
      if (v.find("animations", &x)) players(x, id, place);
    });
    if (v.find("children", &x)) {
      expect(x, Type::array, "children");
      std::size_t i = 0;
      for (auto it = x.begin(); it != x.end(); ++it) object(*it, id, place + ".children[" + std::to_string(i++) + "]");
    }
  }

  void players(const Value& list, ObjectId id, const std::string& place) {
    expect(list, Type::array, "animations");
    std::vector<Player> players;
    for (auto it = list.begin(); it != list.end(); ++it) {
      const Value v = *it;
      expect(v, Type::object, place + ".animations");
      known(v, place + ".animations", {"animation", "time", "weight", "layer", "speed", "loops", "running", "start", "weights"});
      Player p;
      const std::string name = member(v, "animation", std::string());
      p.animation = scene_.find_animation(name);
      if (!p.animation) fail(v, "there is no animation '" + name + "'");
      Value x;
      if (v.find("time", &x)) {
        expect(x, Type::number, "time");
        p.time = x.number();
      }
      p.weight = member(v, "weight", p.weight);
      p.layer = member(v, "layer", p.layer);
      p.speed = member(v, "speed", p.speed);
      p.loops = member(v, "loops", p.loops);
      p.running = member(v, "running", p.running);
      p.start = member(v, "start", p.start);
      if (v.find("weights", &x)) {
        expect(x, Type::object, "weights");
        for (auto w = x.begin(); w != x.end(); ++w) p.weights.emplace_back(w.key(), real(*w, "weights"));
      }
      players.push_back(std::move(p));
    }
    scene_.set_players(id, std::move(players));
  }

  std::string name_;
  const LoadOptions& options_;
  Finder finder_;
  Scene scene_;
  int made_ = 0;
};

class Saver {
 public:
  explicit Saver(const Scene& scene) : scene_(scene) {}

  std::string save() {
    out_.begin_object();
    out_.key("format");
    out_.value(kFormat);
    out_.key("version");
    out_.value(1);
    vec3("ambient", scene_.ambient());
    vec3("background", scene_.background());
    if (scene_.fog().on) {
      out_.key("fog");
      out_.begin_object();
      vec3("color", scene_.fog().color);
      number("start", scene_.fog().start);
      number("end", scene_.fog().end);
      out_.end_object();
    }
    if (!scene_.limits().empty()) {
      out_.key("limits");
      out_.begin_object(true);
      vec3("low", scene_.limits().low);
      vec3("high", scene_.limits().high);
      out_.end_object();
    }
    out_.key("materials");
    out_.begin_object();
    for (const MaterialId id : scene_.materials()) {
      out_.key(scene_.material(id).name);
      material(scene_.material(id).material, "the material '" + scene_.material(id).name + "'");
    }
    out_.end_object();
    out_.key("meshes");
    out_.begin_object();
    for (const MeshId id : scene_.meshes()) mesh(scene_.mesh(id));
    out_.end_object();
    out_.key("animations");
    out_.begin_object();
    for (const AnimationId id : scene_.animations()) {
      const AnimationEntry& entry = scene_.animation(id);
      out_.key(entry.name);
      out_.begin_object(true);
      if (const auto* file = std::get_if<FileSource>(&entry.source)) {
        file_name(file->path, "the animation '" + entry.name + "'");
        if (!file->take.empty()) text("take", file->take);
      } else if (const auto* movement = std::get_if<Movement>(&entry.source)) {
        text("movement", movement->kind);
      } else {
        throw Error("the animation '" + entry.name + "' was made in the program and cannot be written into a scene file");
      }
      out_.end_object();
    }
    out_.end_object();
    out_.key("objects");
    objects({});
    out_.end_object();
    return out_.take() + "\n";
  }

 private:
  void text(const char* key, const std::string& value) {
    out_.key(key);
    out_.value(std::string_view(value));
  }
  // A name that the loader would refuse is refused here, so that nothing is saved that cannot be read again.
  void file_name(const std::string& value, const std::string& owner) {
    try {
      tidy_name(value);
    } catch (const FileError& error) {
      throw Error(owner + " cannot be written into a scene file: " + error.what());
    }
    text("file", value);
  }
  void number(const char* key, float value) {
    out_.key(key);
    out_.value(value);
  }
  void whole(const char* key, std::uint32_t value) {
    out_.key(key);
    out_.value(value);
  }
  void flag(const char* key, bool value) {
    out_.key(key);
    out_.value(value);
  }
  void numbers(const char* key, std::initializer_list<float> values) {
    out_.key(key);
    out_.begin_array(true);
    for (const float v : values) out_.value(v);
    out_.end_array();
  }
  void vec3(const char* key, const Vec3& v) { numbers(key, {v.x, v.y, v.z}); }

  void picture(const char* key, const PictureSource& source, const std::string& owner) {
    if (std::holds_alternative<std::monostate>(source)) return;
    out_.key(key);
    out_.begin_object(true);
    if (const auto* file = std::get_if<std::string>(&source)) {
      file_name(*file, owner);
    } else {
      const Pattern& p = std::get<Pattern>(source);
      text("pattern", p.kind);
      whole("size", static_cast<std::uint32_t>(p.size));
      whole("seed", p.seed);
    }
    out_.end_object();
  }
  void material(const Material& m, const std::string& owner) {
    out_.begin_object(true);
    vec3("color", m.color);
    number("alpha", m.alpha);
    vec3("specular", m.specular);
    number("shininess", m.shininess);
    vec3("glow", m.glow);
    picture("picture", m.picture, owner);
    picture("normals", m.normals, owner);
    numbers("repeat", {m.repeat.x, m.repeat.y});
    const char* blends[] = {"replace", "alpha", "add", "multiply"};
    const char* sides[] = {"front", "back", "both"};
    text("blend", blends[static_cast<int>(m.blend)]);
    text("sides", sides[static_cast<int>(m.sides)]);
    flag("depth_test", m.depth_test);
    flag("depth_write", m.depth_write);
    number("depth_offset", m.depth_offset);
    flag("lit", m.lit);
    out_.end_object();
  }
  void mesh(const MeshEntry& entry) {
    out_.key(entry.name);
    out_.begin_object();
    if (const auto* file = std::get_if<FileSource>(&entry.source)) {
      file_name(file->path, "the mesh '" + entry.name + "'");
    } else if (const auto* s = std::get_if<Shape>(&entry.source)) {
      text("shape", s->kind);
      vec3("size", s->size);
      whole("detail", static_cast<std::uint32_t>(s->detail));
      number("repeat", s->repeat);
      whole("seed", s->seed);
    } else {
      throw Error("the mesh '" + entry.name + "' was made in the program and cannot be written into a scene file");
    }
    out_.key("materials");
    out_.begin_array();
    for (const Material& m : entry.materials) material(m, "the mesh '" + entry.name + "'");
    out_.end_array();
    out_.end_object();
  }

  void objects(ObjectId parent) {
    out_.begin_array();
    for (const ObjectId id : scene_.children(parent)) object(id);
    out_.end_array();
  }
  void object(ObjectId id) {
    out_.begin_object();
    text("name", scene_.name(id));
    const Placement& p = scene_.placement(id);
    vec3("position", p.position);
    numbers("rotation", {p.rotation.w, p.rotation.x, p.rotation.y, p.rotation.z});
    vec3("scale", p.scale);
    if (scene_.layer(id) != 0) whole("layer", static_cast<std::uint32_t>(scene_.layer(id)));
    if (!scene_.visible(id)) flag("visible", false);
    if (!scene_.parent_bone(id).empty()) text("bone", scene_.parent_bone(id));
    if (scene_.type(id) == ObjectType::model) {
      const Model& m = scene_.model(id);
      text("mesh", scene_.mesh(m.mesh).name);
      if (!m.materials.empty()) {
        out_.key("materials");
        out_.begin_array(true);
        for (const MaterialId used : m.materials) {
          if (used) out_.value(std::string_view(scene_.material(used).name));
          else write_null();
        }
        out_.end_array();
      }
      flag("shadows", m.throws_shadow);
      number("draw_distance", m.draw_distance);
      number("fade", m.fade);
    } else if (scene_.type(id) == ObjectType::light) {
      const Light& l = scene_.light(id);
      const char* kinds[] = {"point", "spot", "directional"};
      text("light", kinds[static_cast<int>(l.kind)]);
      vec3("color", l.color);
      number("specular", l.specular);
      number("range", l.range);
      number("angle", l.angle);
      flag("shadows", l.shadows);
      number("bias", l.bias);
      whole("shadow_size", static_cast<std::uint32_t>(l.shadow_size));
      number("shadow_distance", l.shadow_distance);
      number("draw_distance", l.draw_distance);
      number("fade", l.fade);
    } else if (scene_.type(id) == ObjectType::camera) {
      const Camera& c = scene_.camera(id);
      text("type", "camera");
      number("fov", c.fov);
      number("near", c.near);
      number("far", c.far);
      flag("parallel", c.parallel);
      number("height", c.height);
      flag("flipped", c.flipped);
      whole("layers", c.layers);
      if (scene_.view() == id) flag("view", true);
    }
    if (!scene_.players(id).empty()) {
      out_.key("animations");
      out_.begin_array();
      for (const Player& player : scene_.players(id)) {
        out_.begin_object();
        text("animation", scene_.animation(player.animation).name);
        out_.key("time");
        out_.value(player.time);
        number("weight", player.weight);
        out_.key("layer");
        out_.value(player.layer);
        number("speed", player.speed);
        flag("loops", player.loops);
        flag("running", player.running);
        if (!player.start.empty()) text("start", player.start);
        if (!player.weights.empty()) {
          out_.key("weights");
          out_.begin_object(true);
          for (const auto& [bone, weight] : player.weights) number(bone.c_str(), weight);
          out_.end_object();
        }
        out_.end_object();
      }
      out_.end_array();
    }
    if (!scene_.children(id).empty()) {
      out_.key("children");
      objects(id);
    }
    out_.end_object();
  }
  void write_null() { out_.null(); }

  const Scene& scene_;
  json::Writer out_;
};

}  // namespace

Scene parse_scene(const std::string& content, const std::string& name, const std::string& folder, const LoadOptions& options) {
  std::string text = content;
  if (content.size() >= 4 && content.compare(0, 4, kMark, 4) == 0) {
    ByteReader in(content, name);
    in.take(4);
    if (in.u32() != 1) in.fail("a binary scene of an unknown version");
    const std::uint64_t length = in.u64();
    if (length > in.left() || in.left() - length != 4) in.fail("the file does not have the length that it says");
    const std::string_view payload = in.take(length);
    if (in.u32() != checksum(std::string_view(content).substr(0, content.size() - 4))) in.fail("the checksum is wrong");
    text = std::string(payload);
  }
  Loader loader(name, folder, options);
  try {
    return loader.load(text);
  } catch (const FileError&) {
    throw;
  } catch (const Error& error) {
    throw FileError(error.what());
  }
}

Scene load_scene(const std::string& path, const LoadOptions& options) {
  return parse_scene(read_file(path, std::uint64_t{1} << 30U), path, folder_of(path), options);
}

std::string scene_to_json(const Scene& scene) { return Saver(scene).save(); }

std::string scene_to_binary(const Scene& scene) {
  const std::string payload = scene_to_json(scene);
  std::string out(kMark, 4);
  put(out, std::uint32_t{1});
  put(out, static_cast<std::uint64_t>(payload.size()));
  out += payload;
  put(out, checksum(out));
  return out;
}

void save_scene(const Scene& scene, const std::string& path) {
  const bool binary = path.size() >= 4 && path.compare(path.size() - 4, 4, ".bin") == 0;
  write_file(path, binary ? scene_to_binary(scene) : scene_to_json(scene));
}

}  // namespace lanthorn
