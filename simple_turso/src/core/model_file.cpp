// Models: Wavefront OBJ with MTL, and the older binary models and animations.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

#include "bytes.h"
#include "lanthorn/animation.h"
#include "lanthorn/mesh.h"

namespace lanthorn {
namespace {

std::vector<std::string_view> words_of(std::string_view line) {
  std::vector<std::string_view> words;
  std::size_t i = 0;
  while (i < line.size()) {
    const std::size_t begin = line.find_first_not_of(" \t\r", i);
    if (begin == std::string_view::npos) break;
    const std::size_t end = std::min(line.find_first_of(" \t\r", begin), line.size());
    words.push_back(line.substr(begin, end - begin));
    i = end;
  }
  return words;
}

// Everything behind the first word, without the blanks around it: names may contain spaces.
std::string rest_of(std::string_view line) {
  std::size_t begin = line.find_first_not_of(" \t");
  begin = line.find_first_of(" \t", begin);
  begin = line.find_first_not_of(" \t", begin);
  if (begin == std::string_view::npos) return {};
  return std::string(line.substr(begin, line.find_last_not_of(" \t\r") + 1 - begin));
}

struct Lines {
  std::string_view text;
  const std::string& name;
  std::size_t number = 0;
  std::size_t position = 0;
  bool next(std::string_view* line) {
    if (position >= text.size()) return false;
    const std::size_t end = std::min(text.find('\n', position), text.size());
    *line = text.substr(position, end - position);
    position = end + 1;
    ++number;
    return true;
  }
  [[noreturn]] void fail(const std::string& what) const { throw FileError(name + ": line " + std::to_string(number) + ": " + what); }
  float real(std::string_view word) const {
    float value = 0;
    if (!word.empty() && word.front() == '+') word.remove_prefix(1);
    // from_chars does not look at the locale.
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value);
    if (error != std::errc() || end != word.data() + word.size() || !std::isfinite(value)) fail("'" + std::string(word) + "' is not a number");
    return value;
  }
  // A number of an OBJ file: from 1, or negative from the end. Gives a place from 0.
  std::size_t index(std::string_view word, std::size_t count) const {
    long long value = 0;
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value);
    if (error != std::errc() || end != word.data() + word.size()) fail("'" + std::string(word) + "' is not a number");
    if (value < 0) value += static_cast<long long>(count) + 1;
    if (value < 1 || value > static_cast<long long>(count)) fail("number " + std::string(word) + " of " + std::to_string(count) + " is out of range");
    return static_cast<std::size_t>(value - 1);
  }
  Vec3 vector(const std::vector<std::string_view>& words) const {
    if (words.size() < 4) fail("three numbers are expected");
    return {real(words[1]), real(words[2]), real(words[3])};
  }
};

void read_materials(std::string_view text, const std::string& name, ModelFile* model, std::set<std::string>* unknown) {
  Lines lines{text, name};
  std::string_view line;
  ModelFile::Material* material = nullptr;
  while (lines.next(&line)) {
    const std::vector<std::string_view> words = words_of(line);
    if (words.empty() || words[0][0] == '#') continue;
    const std::string_view key = words[0];
    if (key == "newmtl") {
      model->materials.push_back({});
      material = &model->materials.back();
      material->name = rest_of(line);
    } else if (material == nullptr) {
      lines.fail("'" + std::string(key) + "' before the first material");
    } else if (key == "Kd") {
      material->color = larger(lines.vector(words), {});
    } else if (key == "Ks") {
      material->specular = larger(lines.vector(words), {});
    } else if ((key == "Ns" || key == "d" || key == "Tr") && words.size() >= 2) {
      const float value = lines.real(words[1]);
      if (key == "Ns") material->shininess = std::max(value, 0.0F);
      else material->alpha = clamp(key == "d" ? value : 1 - value, 0, 1);
    } else if (key == "map_Kd") {
      material->picture = rest_of(line);
    } else if (key == "map_Bump" || key == "map_bump" || key == "bump" || key == "norm") {
      material->normals = std::string(words.back());
    } else {
      unknown->insert(std::string(key));
    }
  }
}

ModelFile read_obj(std::string_view text, const std::string& name, const ReadPart& read, const Report& report) {
  ModelFile model;
  std::vector<Vec3> positions, normals;
  std::vector<Vec2> uvs;
  std::map<std::tuple<std::size_t, std::size_t, std::size_t>, std::uint32_t> made;
  std::vector<std::vector<std::uint32_t>> parts;
  std::map<std::string, std::uint32_t> used;
  std::map<std::string, std::size_t> ignored;
  std::set<std::string> unknown_material_lines;
  const auto part_of = [&](const std::string& material) {
    const auto [place, fresh] = used.emplace(material, static_cast<std::uint32_t>(parts.size()));
    if (fresh) {
      parts.emplace_back();
      model.mesh.materials.push_back(material);
    }
    return place->second;
  };
  std::string current = "surface";
  Lines lines{text, name};
  std::string_view line;
  std::vector<std::uint32_t> corners;
  while (lines.next(&line)) {
    const std::vector<std::string_view> words = words_of(line);
    if (words.empty() || words[0][0] == '#') continue;
    const std::string_view key = words[0];
    if (key == "v") {
      // The file is right-handed: z changes its sign, and every triangle its direction.
      const Vec3 p = lines.vector(words);
      positions.push_back({p.x, p.y, -p.z});
    } else if (key == "vn") {
      const Vec3 n = lines.vector(words);
      normals.push_back({n.x, n.y, -n.z});
    } else if (key == "vt") {
      if (words.size() < 2) lines.fail("a number is expected");
      uvs.push_back({lines.real(words[1]), words.size() > 2 ? 1 - lines.real(words[2]) : 1});
    } else if (key == "f") {
      if (words.size() < 4) lines.fail("a face needs three corners");
      corners.clear();
      for (std::size_t w = 1; w < words.size(); ++w) {
        const std::string_view word = words[w];
        const std::size_t first = word.find('/');
        const std::size_t second = first == std::string_view::npos ? first : word.find('/', first + 1);
        constexpr std::size_t kNo = ~std::size_t{0};
        const std::size_t p = lines.index(word.substr(0, first), positions.size());
        std::size_t t = kNo, n = kNo;
        if (first != std::string_view::npos) {
          const std::string_view middle = word.substr(first + 1, second == std::string_view::npos ? second : second - first - 1);
          if (!middle.empty()) t = lines.index(middle, uvs.size());
        }
        if (second != std::string_view::npos) n = lines.index(word.substr(second + 1), normals.size());
        const auto [place, fresh] = made.emplace(std::make_tuple(p, t, n), static_cast<std::uint32_t>(model.mesh.vertices.size()));
        if (fresh) {
          Vertex vertex;
          vertex.position = positions[p];
          if (t != kNo) vertex.uv = uvs[t];
          if (n != kNo) vertex.normal = normalize(normals[n]);
          model.mesh.vertices.push_back(vertex);
        }
        corners.push_back(place->second);
      }
      std::vector<std::uint32_t>& indices = parts[part_of(current)];
      for (std::size_t i = 2; i < corners.size(); ++i) indices.insert(indices.end(), {corners[0], corners[i], corners[i - 1]});
    } else if (key == "usemtl") {
      current = rest_of(line);
      if (current.empty()) current = "surface";
    } else if (key == "mtllib") {
      try {
        read_materials(read(rest_of(line)), rest_of(line), &model, &unknown_material_lines);
      } catch (const FileError& error) {
        // Without its materials the body is still whole.
        if (report) report(error.what());
      }
    } else if (key != "o" && key != "g") {
      ++ignored[std::string(key)];
    }
  }
  if (report) {
    for (const auto& [key, count] : ignored) report(name + ": " + std::to_string(count) + " lines '" + key + "' are not supported and were left out");
    for (const std::string& key : unknown_material_lines) report(name + ": the material setting '" + key + "' is not supported");
  }
  Detail detail;
  for (std::uint32_t m = 0; m < parts.size(); ++m) {
    detail.parts.push_back({static_cast<std::uint32_t>(model.mesh.indices.size()), static_cast<std::uint32_t>(parts[m].size()), m});
    model.mesh.indices.insert(model.mesh.indices.end(), parts[m].begin(), parts[m].end());
  }
  if (model.mesh.indices.empty()) throw FileError(name + ": the file has no faces");
  model.mesh.details.push_back(std::move(detail));
  // The materials in the order of the parts of the mesh.
  std::vector<ModelFile::Material> ordered;
  for (const std::string& material : model.mesh.materials) {
    const auto found = std::find_if(model.materials.begin(), model.materials.end(), [&](const ModelFile::Material& m) { return m.name == material; });
    ModelFile::Material fallback;
    fallback.name = material;
    ordered.push_back(found == model.materials.end() ? fallback : *found);
  }
  model.materials = std::move(ordered);
  return model;
}

Vec3 vec3(ByteReader& in) {
  const float x = in.f32(), y = in.f32(), z = in.f32();
  return {x, y, z};
}

ModelFile read_binary(std::string_view file, const std::string& name) {
  ByteReader in(file, name);
  in.take(4);
  struct Buffer {
    std::vector<Vertex> vertices;
    std::vector<std::array<float, 4>> weights;
    std::vector<std::array<std::uint8_t, 4>> bones;
  };
  std::vector<Buffer> buffers(in.count("vertex buffers", 16));
  for (Buffer& buffer : buffers) {
    const std::uint32_t count = in.u32();
    const std::uint32_t mask = in.u32();
    in.take(8);
    if (mask >= 2048) in.fail("unknown elements of vertices, mask " + std::to_string(mask));
    constexpr std::uint32_t kSizes[11] = {12, 12, 4, 8, 8, 12, 12, 16, 16, 4, 4};
    std::uint32_t stride = 0;
    for (std::uint32_t bit = 0; bit < 11; ++bit) stride += (mask >> bit & 1U) != 0 ? kSizes[bit] : 0;
    if ((mask & 1U) == 0) in.fail("vertices without positions");
    if (std::uint64_t{count} * stride > in.left()) in.fail(std::to_string(count) + " vertices do not fit into the file");
    buffer.vertices.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      Vertex& vertex = buffer.vertices[i];
      for (std::uint32_t bit = 0; bit < 11; ++bit) {
        if ((mask >> bit & 1U) == 0) continue;
        switch (bit) {
          case 0: vertex.position = vec3(in); break;
          case 1: vertex.normal = vec3(in); break;
          case 3: vertex.uv.x = in.f32(); vertex.uv.y = in.f32(); break;
          case 7: vertex.tangent.x = in.f32(); vertex.tangent.y = in.f32(); vertex.tangent.z = in.f32(); vertex.tangent.w = in.f32() < 0 ? -1.0F : 1.0F; break;
          case 8: {
            std::array<float, 4> w{};
            for (float& value : w) value = in.f32();
            buffer.weights.push_back(w);
            break;
          }
          case 9: {
            std::array<std::uint8_t, 4> b{};
            for (std::uint8_t& value : b) value = in.u8();
            buffer.bones.push_back(b);
            break;
          }
          default: in.take(kSizes[bit]);
        }
      }
    }
  }
  std::vector<std::vector<std::uint32_t>> index_buffers(in.count("index buffers", 8));
  for (auto& indices : index_buffers) {
    const std::uint32_t count = in.u32();
    const std::uint32_t size = in.u32();
    if (size != 2 && size != 4) in.fail("indices of " + std::to_string(size) + " bytes");
    if (std::uint64_t{count} * size > in.left()) in.fail(std::to_string(count) + " indices do not fit into the file");
    indices.resize(count);
    for (std::uint32_t& index : indices) index = size == 2 ? in.u16() : in.u32();
  }
  struct Level {
    float distance;
    std::uint32_t kind, vertices, indices, first, count;
  };
  struct Geometry {
    std::vector<std::uint32_t> table;
    std::vector<Level> levels;
  };
  std::vector<Geometry> geometries(in.count("geometries", 8));
  for (Geometry& geometry : geometries) {
    geometry.table.resize(in.count("bones of a table", 4));
    for (std::uint32_t& entry : geometry.table) entry = in.u32();
    geometry.levels.resize(in.count("levels of detail", 24));
    if (geometry.levels.empty()) in.fail("a geometry without a level of detail");
    for (Level& level : geometry.levels) {
      level.distance = in.f32();
      level.kind = in.u32();
      level.vertices = in.u32();
      level.indices = in.u32();
      level.first = in.u32();
      level.count = in.u32();
      if (!std::isfinite(level.distance) || level.distance < 0) in.fail("a distance that is not a number of 0 or more");
      if (level.kind != 0 && level.kind != 3 && level.kind != 5) in.fail("lines and points are not supported");
      if (level.vertices >= buffers.size() || level.indices >= index_buffers.size()) in.fail("a buffer that does not exist");
      if (std::uint64_t{level.first} + level.count > index_buffers[level.indices].size()) in.fail("indices beyond the end of their buffer");
    }
  }
  if (in.u32() != 0) in.fail("morphs are not supported");
  ModelFile model;
  Mesh& mesh = model.mesh;
  const std::uint32_t bone_count = in.count("bones", 100);
  if (bone_count > kMostBones) in.fail(std::to_string(bone_count) + " bones, " + std::to_string(kMostBones) + " are possible");
  std::vector<Bone> bones(bone_count);
  std::vector<std::uint32_t> parents(bone_count);
  for (std::uint32_t i = 0; i < bone_count; ++i) {
    Bone& bone = bones[i];
    bone.name = in.text();
    parents[i] = in.u32();
    if (parents[i] >= bone_count) in.fail("a parent of a bone that does not exist");
    bone.rest.position = vec3(in);
    Quat q;
    q.w = in.f32();
    q.x = in.f32();
    q.y = in.f32();
    q.z = in.f32();
    bone.rest.rotation = normalize(q);
    bone.rest.scale = vec3(in);
    float m[12];
    for (float& value : m) value = in.f32();
    bone.to_bone = Affine({m[0], m[4], m[8]}, {m[1], m[5], m[9]}, {m[2], m[6], m[10]}, {m[3], m[7], m[11]});
    const std::uint8_t flags = in.u8();
    if ((flags & 1U) != 0) in.take(4);
    if ((flags & 2U) != 0) in.take(24);
  }
  // Parents must come before their children here.
  std::vector<std::uint32_t> place(bone_count, ~0U);
  while (mesh.bones.size() < bone_count) {
    const std::size_t before = mesh.bones.size();
    for (std::uint32_t i = 0; i < bone_count; ++i) {
      if (place[i] != ~0U || (parents[i] != i && place[parents[i]] == ~0U)) continue;
      place[i] = static_cast<std::uint32_t>(mesh.bones.size());
      mesh.bones.push_back(bones[i]);
      mesh.bones.back().parent = parents[i] == i ? -1 : static_cast<int>(place[parents[i]]);
    }
    if (mesh.bones.size() == before) in.fail("the bones do not form a tree");
  }
  in.take(24);  // the box of the whole model; it is computed from the vertices

  // Every geometry is one part with its own material. A level of detail of the mesh starts wherever one of a geometry starts.
  std::set<float> distances{0};
  for (const Geometry& geometry : geometries) {
    for (const Level& level : geometry.levels) distances.insert(level.distance);
  }
  // A copy of a vertex buffer serves for all geometries with the same table of bones.
  std::map<std::tuple<std::uint32_t, std::vector<std::uint32_t>>, std::uint32_t> copies;
  // Geometries may share buffers, so a small file can stand for a very large model.
  const std::uint64_t most_bytes = (64U << 20U) + 10 * std::uint64_t{file.size()};
  const auto check_size = [&](std::uint64_t vertices, std::uint64_t indices) {
    if ((mesh.vertices.size() + vertices) * sizeof(Vertex) + (mesh.indices.size() + indices) * 4 > most_bytes) {
      in.fail("the model would need more than " + std::to_string(most_bytes >> 20U) + " MB, too much for a file of this size");
    }
  };
  std::map<std::tuple<std::size_t, std::size_t>, Part> built;
  for (std::size_t g = 0; g < geometries.size(); ++g) mesh.materials.push_back("geometry " + std::to_string(g));
  for (const float distance : distances) {
    Detail detail{distance, {}};
    for (std::size_t g = 0; g < geometries.size(); ++g) {
      const Geometry& geometry = geometries[g];
      std::size_t l = 0;
      while (l + 1 < geometry.levels.size() && geometry.levels[l + 1].distance <= distance) ++l;
      const auto known = built.find({g, l});
      if (known != built.end()) {
        detail.parts.push_back(known->second);
        continue;
      }
      const Level& level = geometry.levels[l];
      const Buffer& buffer = buffers[level.vertices];
      const auto [copy, fresh] = copies.emplace(std::make_tuple(level.vertices, geometry.table), static_cast<std::uint32_t>(mesh.vertices.size()));
      if (fresh) {
        check_size(buffer.vertices.size(), 0);
        for (std::size_t i = 0; i < buffer.vertices.size(); ++i) {
          Vertex vertex = buffer.vertices[i];
          if (bone_count != 0) {
            if (buffer.weights.empty() || buffer.bones.empty()) in.fail("a model with bones needs weights in every vertex");
            float sum = 0;
            for (const float w : buffer.weights[i]) {
              if (!(w >= 0) || !std::isfinite(w)) in.fail("a weight that is not a number of 0 or more");
              sum += w;
            }
            if (!(sum > 0) || !std::isfinite(sum)) in.fail("a vertex without weight");
            std::int32_t left = 65535;
            std::size_t largest = 0;
            for (std::size_t k = 0; k < 4; ++k) {
              const auto part = static_cast<std::int32_t>(buffer.weights[i][k] / sum * 65535.0F);
              vertex.weights[k] = static_cast<std::uint16_t>(std::min(part, left));
              left -= vertex.weights[k];
              if (vertex.weights[k] > vertex.weights[largest]) largest = k;
              std::uint32_t bone = buffer.bones[i][k];
              if (vertex.weights[k] == 0) continue;
              if (!geometry.table.empty()) {
                if (bone >= geometry.table.size()) in.fail("a place beyond the end of a bone table");
                bone = geometry.table[bone];
              }
              if (bone >= bone_count) in.fail("a bone that does not exist");
              vertex.bones[k] = static_cast<std::uint16_t>(place[bone]);
            }
            vertex.weights[largest] = static_cast<std::uint16_t>(vertex.weights[largest] + left);
          }
          mesh.vertices.push_back(vertex);
        }
      }
      const std::uint32_t base = copy->second;
      Part part{static_cast<std::uint32_t>(mesh.indices.size()), 0, static_cast<std::uint32_t>(g)};
      const std::vector<std::uint32_t>& source = index_buffers[level.indices];
      const auto at = [&](std::uint32_t i) {
        const std::uint32_t index = source[level.first + i];
        if (index >= buffer.vertices.size()) in.fail("index " + std::to_string(index) + " of " + std::to_string(buffer.vertices.size()) + " vertices");
        return base + index;
      };
      const std::uint32_t step = level.kind == 0 ? 3 : 1;
      check_size(0, level.count / step * std::uint64_t{3});
      for (std::uint32_t i = 0; i + 2 < level.count; i += step) {
        if (level.kind == 0) mesh.indices.insert(mesh.indices.end(), {at(i), at(i + 1), at(i + 2)});
        else if (level.kind == 3) mesh.indices.insert(mesh.indices.end(), {at(i), at(i + 1 + i % 2), at(i + 2 - i % 2)});
        else mesh.indices.insert(mesh.indices.end(), {at(0), at(i + 1), at(i + 2)});
      }
      part.count = static_cast<std::uint32_t>(mesh.indices.size()) - part.first;
      built.emplace(std::make_tuple(g, l), part);
      detail.parts.push_back(part);
    }
    mesh.details.push_back(std::move(detail));
    if (mesh.details.size() > 64) in.fail("too many levels of detail");
  }
  if (mesh.indices.empty()) in.fail("the model has no triangles");
  for (const std::string& material : mesh.materials) {
    model.materials.push_back({});
    model.materials.back().name = material;
  }
  return model;
}

std::string number(float value) {
  char buffer[32];
  const auto result = std::to_chars(buffer, buffer + sizeof buffer, value == 0 ? 0.0F : value);
  return std::string(buffer, result.ptr);
}

}  // namespace

ModelFile read_model(std::string_view file, const std::string& name, const ReadPart& read, const Report& report) {
  ModelFile model;
  if (file.substr(0, 4) == "UMDL") {
    model = read_binary(file, name);
  } else {
    if (file.substr(0, 4) == "glTF" || (!file.empty() && file.front() == '{')) throw FileError(name + ": glTF models are not supported");
    if (file.find('\0') != std::string_view::npos) throw FileError(name + ": not a model of a known kind");
    model = read_obj(file, name, read, report);
  }
  try {
    model.mesh.finish();
  } catch (const Error& error) {
    throw FileError(name + ": " + error.what());
  }
  return model;
}

std::vector<Animation> read_animations(std::string_view file, const std::string& name, const std::function<std::string(const std::string&)>&) {
  if (file.substr(0, 4) != "UANI") throw FileError(name + ": not an animation of a known kind");
  ByteReader in(file, name);
  in.take(4);
  Animation animation;
  animation.name = in.text();
  animation.length = in.f32();
  animation.tracks.resize(in.count("tracks", 6));
  for (Track& track : animation.tracks) {
    track.target = in.text();
    const std::uint8_t mask = in.u8();
    if (mask >= 8) in.fail("unknown values in a track, mask " + std::to_string(mask));
    const std::uint32_t keys = in.count("keys", 4U + ((mask & 1U) != 0 ? 12U : 0U) + ((mask & 2U) != 0 ? 16U : 0U) + ((mask & 4U) != 0 ? 12U : 0U));
    float last = 0;
    for (std::uint32_t k = 0; k < keys; ++k) {
      const float time = in.f32();
      if (!(time >= last)) in.fail("times of keys that do not grow");
      // Of several keys at one time the first one counts.
      const bool again = k != 0 && time == last;
      last = time;
      if ((mask & 1U) != 0) {
        const Vec3 value = vec3(in);
        if (!again) track.positions.push_back({time, value});
      }
      if ((mask & 2U) != 0) {
        Quat q;
        q.w = in.f32();
        q.x = in.f32();
        q.y = in.f32();
        q.z = in.f32();
        if (!again) track.rotations.push_back({time, normalize(q)});
      }
      if ((mask & 4U) != 0) {
        const Vec3 value = vec3(in);
        if (!again) track.scales.push_back({time, value});
      }
    }
  }
  try {
    animation.check();
  } catch (const Error& error) {
    throw FileError(name + ": " + error.what());
  }
  return {animation};
}

std::string write_obj(const ModelFile& model, const std::string& material_file) {
  const Mesh& mesh = model.mesh;
  std::string out = "mtllib " + material_file + "\n";
  for (const Vertex& v : mesh.vertices) out += "v " + number(v.position.x) + " " + number(v.position.y) + " " + number(-v.position.z) + "\n";
  for (const Vertex& v : mesh.vertices) out += "vt " + number(v.uv.x) + " " + number(1 - v.uv.y) + "\n";
  for (const Vertex& v : mesh.vertices) out += "vn " + number(v.normal.x) + " " + number(v.normal.y) + " " + number(-v.normal.z) + "\n";
  for (const Part& part : mesh.details.at(0).parts) {
    out += "usemtl " + mesh.materials.at(part.material) + "\n";
    for (std::uint32_t i = part.first; i < part.first + part.count; i += 3) {
      out += "f";
      for (const std::uint32_t corner : {mesh.indices[i], mesh.indices[i + 2], mesh.indices[i + 1]}) {
        const std::string n = std::to_string(corner + 1);
        out += " " + n;
        out += "/" + n;
        out += "/" + n;
      }
      out += "\n";
    }
  }
  return out;
}

std::string write_mtl(const ModelFile& model) {
  std::string out;
  const auto color = [](const Vec3& c) { return number(c.x) + " " + number(c.y) + " " + number(c.z); };
  for (const ModelFile::Material& m : model.materials) {
    out += "newmtl " + m.name + "\nKd " + color(m.color) + "\nKs " + color(m.specular) + "\nNs " + number(m.shininess) + "\nd " + number(m.alpha) + "\n";
    if (!m.picture.empty()) out += "map_Kd " + m.picture + "\n";
    if (!m.normals.empty()) out += "norm " + m.normals + "\n";
  }
  return out;
}

}  // namespace lanthorn
