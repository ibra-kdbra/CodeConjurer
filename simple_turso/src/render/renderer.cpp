#include "lanthorn/renderer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <set>
#include <tuple>

#include "box_tree.h"
#include "gl.h"
#include "lanthorn/files.h"
#include "lanthorn/text.h"
#include "shaders.h"

namespace lanthorn {
namespace {

struct Functions {
#define LANTHORN_MEMBER(type, name) type name = nullptr;
  LANTHORN_GL(LANTHORN_MEMBER)
#undef LANTHORN_MEMBER
};

struct GpuMesh {
  std::shared_ptr<const Mesh> mesh;  // kept so that the address stays taken
  GLuint array = 0, vertices = 0, indices = 0;
  std::uint64_t used = 0;
};

struct Instance {
  float x[4], y[4], z[4], origin[4];  // x[3] is the fade, y[3] the first bone or -1
};

// Instances that are drawn with one call.
struct Batch {
  const Mesh* mesh;
  std::uint32_t detail, part;
  const Material* material;
  bool mirrored;
  float depth;  // of mixed surfaces, which are drawn one by one
  std::vector<Instance> instances;
};

using Cell = std::pair<int, int>;
constexpr float kCell = 24;

bool mixed(const Material& m) { return m.blend != Blend::replace || !m.depth_test || !m.depth_write; }

double milliseconds(std::chrono::steady_clock::time_point& since) {
  const auto now = std::chrono::steady_clock::now();
  const double result = std::chrono::duration<double, std::milli>(now - since).count();
  since = now;
  return result;
}

}  // namespace

struct Renderer::State {
  Functions gl;
  bool check_errors = false;
  Report report;
  std::map<std::string, GLuint> programs;
  std::map<std::pair<GLuint, std::string>, GLint> uniforms;
  std::map<const Mesh*, GpuMesh> meshes;
  std::map<std::string, GLuint> textures;
  std::set<std::string> reported;
  ShadowCache cache;
  std::set<Cell> visible;  // cells that were seen in the last frame
  const Scene* scene = nullptr;
  std::uint64_t frame = 0;

  int width = 0, height = 0;
  GLuint hdr = 0, color = 0, normals = 0, depth = 0;
  GLuint atlas_frame = 0, atlas = 0;
  int atlas_size = 4096;
  int largest = 4096;
  GLuint empty_array = 0, instances = 0, line_array = 0, lines = 0;
  GLuint light_buffer = 0, tile_buffer = 0, index_buffer = 0, face_buffer = 0, bone_buffer = 0;
  GLuint light_texture = 0, tile_texture = 0, index_texture = 0, face_texture = 0, bone_texture = 0;
  GLuint out_frame = 0, out_color = 0;
  GLuint query = 0, timer = 0;
  int out_width = 0, out_height = 0;

  void check(const char* pass) {
    if (!check_errors) return;
    const GLenum error = gl.GetError();
    if (error != GL_NO_ERROR) throw Error(std::string("OpenGL error ") + std::to_string(error) + " after " + pass);
  }

  GLuint compile(GLenum kind, const std::string& name, const std::vector<std::string>& defines, const ShaderSource& source) {
    std::vector<std::string> all = defines;
    all.emplace_back(kind == GL_VERTEX_SHADER ? "VERTEX" : "FRAGMENT");
    const ShaderText text = expand_shader(name, source, all);
    const GLuint shader = gl.CreateShader(kind);
    const char* begin = text.text.c_str();
    gl.ShaderSource(shader, 1, &begin, nullptr);
    gl.CompileShader(shader);
    GLint good = 0;
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &good);
    if (good == 0) {
      GLint length = 0;
      gl.GetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
      std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
      gl.GetShaderInfoLog(shader, length, nullptr, log.data());
      gl.DeleteShader(shader);
      throw Error("the shader " + name + " does not compile:\n" + name_shader_files(log.c_str(), text.files));
    }
    return shader;
  }

  GLuint build(const std::string& name, const std::vector<std::string>& defines, const ShaderSource& source) {
    const GLuint vertex = compile(GL_VERTEX_SHADER, name, defines, source);
    GLuint fragment = 0;
    try {
      fragment = compile(GL_FRAGMENT_SHADER, name, defines, source);
    } catch (const Error&) {
      gl.DeleteShader(vertex);
      throw;
    }
    const GLuint program = gl.CreateProgram();
    gl.AttachShader(program, vertex);
    gl.AttachShader(program, fragment);
    gl.LinkProgram(program);
    gl.DeleteShader(vertex);
    gl.DeleteShader(fragment);
    GLint good = 0;
    gl.GetProgramiv(program, GL_LINK_STATUS, &good);
    if (good == 0) {
      std::array<char, 4096> log{};
      gl.GetProgramInfoLog(program, static_cast<GLsizei>(log.size()), nullptr, log.data());
      gl.DeleteProgram(program);
      throw Error("the shader " + name + " does not link:\n" + log.data());
    }
    return program;
  }

  GLuint program(const std::string& file, const std::string& define = {}) {
    GLuint& result = programs[file + " " + define];
    if (result == 0) {
      std::vector<std::string> defines;
      if (!define.empty()) defines.push_back(define);
      result = build(file, defines, [](const std::string& name) -> std::optional<std::string> {
        for (const auto* shader = kShaders; shader->first != nullptr; ++shader) {
          if (name == shader->first) return std::string(shader->second);
        }
        return std::nullopt;
      });
    }
    return result;
  }

  GLint at(GLuint of, const char* name) {
    const auto key = std::make_pair(of, std::string(name));
    const auto known = uniforms.find(key);
    if (known != uniforms.end()) return known->second;
    return uniforms[key] = gl.GetUniformLocation(of, name);
  }
  void sampler(GLuint of, const char* name, int unit) { gl.Uniform1i(at(of, name), unit); }

  GLuint texture(GLenum filter, GLenum wrap) {
    GLuint id = 0;
    gl.GenTextures(1, &id);
    gl.BindTexture(GL_TEXTURE_2D, id);
    for (const GLenum side : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) gl.TexParameteri(GL_TEXTURE_2D, side, static_cast<GLint>(wrap));
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(filter));
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(filter));
    return id;
  }
  void image(GLint format, int w, int h, GLenum layout, GLenum type, const void* data) {
    gl.TexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, layout, type, data);
  }

  GLuint upload(const Picture& picture) {
    const Picture levels = with_levels(to_rgba8(picture));
    const GLuint id = texture(GL_LINEAR, GL_REPEAT);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(levels.levels.size() - 1));
    for (std::size_t l = 0; l < levels.levels.size(); ++l) {
      const Picture::Level& level = levels.levels[l];
      gl.TexImage2D(GL_TEXTURE_2D, static_cast<GLint>(l), GL_RGBA8, level.width, level.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, levels.bytes.data() + level.offset);
    }
    return id;
  }

  // The texture of a source of a material; never the one that was bound before.
  GLuint source_texture(const Scene& of, const PictureSource& source, bool bumps) {
    std::string key = bumps ? "n" : "c";
    const auto* file = std::get_if<std::string>(&source);
    const auto* pattern = std::get_if<Pattern>(&source);
    if (file != nullptr) {
      std::string path = *file;
      if (!path.empty() && path.front() != '/') {
        Finder finder;
        for (const std::string& folder : of.folders) finder.add(folder);
        if (of.folders.empty()) finder.add(".");
        try {
          path = finder.find(*file);
        } catch (const FileError&) {
          path.clear();
        }
        if (path.empty()) path = "?" + *file;
      }
      key += "f" + path;
    } else if (pattern != nullptr) {
      key += "p" + pattern->kind + " " + std::to_string(pattern->size) + " " + std::to_string(pattern->seed);
    }
    const auto known = textures.find(key);
    if (known != textures.end()) return known->second;
    Picture picture(1, 1);
    const std::array<std::uint8_t, 4> plain = bumps ? std::array<std::uint8_t, 4>{128, 128, 255, 255} : std::array<std::uint8_t, 4>{255, 255, 255, 255};
    std::copy(plain.begin(), plain.end(), picture.bytes.begin());
    try {
      if (file != nullptr) picture = read_picture(read_file(key.substr(2)), *file);
      if (pattern != nullptr) picture = bumps ? make_pattern_normals(*pattern) : make_pattern(*pattern);
    } catch (const Error& error) {
      if (reported.insert(*file).second && report) report(*file + ": cannot be used as a picture (" + error.what() + ")");
      if (!bumps) picture = make_pattern({"checker", 64, 1});
    }
    // Uploading binds the new texture, so it happens on a unit that no shader reads.
    gl.ActiveTexture(GL_TEXTURE8);
    return textures[key] = upload(picture);
  }

  const GpuMesh& mesh(const std::shared_ptr<const Mesh>& source) {
    GpuMesh& result = meshes[source.get()];
    result.used = frame;
    if (result.array != 0) return result;
    result.mesh = source;
    gl.GenVertexArrays(1, &result.array);
    gl.BindVertexArray(result.array);
    gl.GenBuffers(1, &result.vertices);
    gl.BindBuffer(GL_ARRAY_BUFFER, result.vertices);
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(source->vertices.size() * sizeof(Vertex)), source->vertices.data(), GL_STATIC_DRAW);
    const auto attribute = [&](GLuint index, GLint count, GLenum type, GLboolean normalize, std::size_t offset) {
      gl.EnableVertexAttribArray(index);
      gl.VertexAttribPointer(index, count, type, normalize, sizeof(Vertex), reinterpret_cast<const void*>(offset));
    };
    attribute(0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
    attribute(1, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, normal));
    attribute(2, 2, GL_FLOAT, GL_FALSE, offsetof(Vertex, uv));
    attribute(3, 4, GL_FLOAT, GL_FALSE, offsetof(Vertex, tangent));
    gl.EnableVertexAttribArray(4);
    gl.VertexAttribIPointer(4, 4, GL_UNSIGNED_SHORT, sizeof(Vertex), reinterpret_cast<const void*>(offsetof(Vertex, bones)));
    attribute(5, 4, GL_UNSIGNED_SHORT, GL_TRUE, offsetof(Vertex, weights));
    for (GLuint i = 6; i < 10; ++i) {
      gl.EnableVertexAttribArray(i);
      gl.VertexAttribDivisor(i, 1);
    }
    gl.GenBuffers(1, &result.indices);
    gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, result.indices);
    gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(source->indices.size() * 4), source->indices.data(), GL_STATIC_DRAW);
    return result;
  }

  void drop(GpuMesh& mesh) {
    gl.DeleteVertexArrays(1, &mesh.array);
    gl.DeleteBuffers(1, &mesh.vertices);
    gl.DeleteBuffers(1, &mesh.indices);
  }

  void fill(GLuint buffer, const void* data, std::size_t size) {
    static const float nothing[4] = {};
    gl.BindBuffer(GL_TEXTURE_BUFFER, buffer);
    gl.BufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(size != 0 ? size : sizeof nothing), size != 0 ? data : nothing, GL_STREAM_DRAW);
  }
  void texture_buffer(GLuint* buffer, GLuint* view, GLenum format) {
    gl.GenBuffers(1, buffer);
    fill(*buffer, nullptr, 0);
    gl.GenTextures(1, view);
    gl.BindTexture(GL_TEXTURE_BUFFER, *view);
    gl.TexBuffer(GL_TEXTURE_BUFFER, format, *buffer);
  }
  void bind(int unit, GLenum target, GLuint id) {
    gl.ActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    gl.BindTexture(target, id);
  }

  void resize(int w, int h) {
    if (w == width && h == height) return;
    gl.DeleteTextures(1, &color);
    gl.DeleteTextures(1, &normals);
    gl.DeleteTextures(1, &depth);
    gl.ActiveTexture(GL_TEXTURE0);
    color = texture(GL_NEAREST, GL_CLAMP_TO_EDGE);
    image(GL_RGBA16F, w, h, GL_RGBA, GL_FLOAT, nullptr);
    normals = texture(GL_NEAREST, GL_CLAMP_TO_EDGE);
    image(GL_RGB10_A2, w, h, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    depth = texture(GL_NEAREST, GL_CLAMP_TO_EDGE);
    image(GL_DEPTH_COMPONENT24, w, h, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    gl.BindFramebuffer(GL_FRAMEBUFFER, hdr);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, normals, 0);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    const GLenum both[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    gl.DrawBuffers(2, both);
    if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) throw Error("OpenGL cannot draw pictures of " + std::to_string(w) + " x " + std::to_string(h));
    width = w;
    height = h;
  }

  Instance instance(const Scene& of, const DrawItem& item, int first_bone) const {
    const Affine& a = of.world_of(of.model_states()[item.model].object);
    return {{a.x.x, a.x.y, a.x.z, item.fade},
            {a.y.x, a.y.y, a.y.z, static_cast<float>(first_bone)},
            {a.z.x, a.z.y, a.z.z, 0},
            {a.origin.x, a.origin.y, a.origin.z, 0}};
  }

  // Groups the models into as few calls as possible. Surfaces that mix with what is behind them go to `later`, one by one.
  // What a part of a model is made of: its own material, or that of the mesh.
  static const Material& material_of(const Scene& of, const Scene::ModelState& state, const Part& part) {
    if (part.material < state.model.materials.size()) {
      if (const MaterialEntry* own = of.material_at(state.model.materials[part.material])) return own->material;
    }
    return of.mesh_at(state.model.mesh.place).materials[part.material];
  }

  void batch(const Scene& of, const std::vector<DrawItem>& items, const std::vector<int>& bones, std::vector<Batch>& solid, std::vector<Batch>* later) const {
    std::map<std::tuple<const Mesh*, std::uint32_t, std::uint32_t, const Material*, bool>, std::size_t> known;
    for (const DrawItem& item : items) {
      const Scene::ModelState& state = of.model_states()[item.model];
      const Mesh& mesh = *state.mesh;
      const bool mirrored = of.world_of(state.object).determinant() < 0;
      const Instance one = instance(of, item, bones[item.model]);
      for (std::uint32_t p = 0; p < mesh.details[item.detail].parts.size(); ++p) {
        const Part& part = mesh.details[item.detail].parts[p];
        const Material* material = &material_of(of, state, part);
        if (part.count == 0) continue;
        if (mixed(*material)) {
          if (later != nullptr) {
            later->push_back({&mesh, item.detail, p, material, mirrored, item.depth, {one}});
          } else if (material->blend == Blend::replace || material->blend == Blend::alpha) {
            solid.push_back({&mesh, item.detail, p, material, mirrored, 0, {one}});  // throws a shadow
          }
          continue;
        }
        const auto [place, fresh] = known.emplace(std::make_tuple(&mesh, item.detail, p, material, mirrored), solid.size());
        if (fresh) solid.push_back({&mesh, item.detail, p, material, mirrored, 0, {}});
        solid[place->second].instances.push_back(one);
      }
    }
  }

  void issue(const std::shared_ptr<const Mesh>& source, const Batch& batch, FrameStats* stats) {
    const GpuMesh& gpu = mesh(source);
    gl.BindVertexArray(gpu.array);
    gl.BindBuffer(GL_ARRAY_BUFFER, instances);
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch.instances.size() * sizeof(Instance)), batch.instances.data(), GL_STREAM_DRAW);
    for (GLuint i = 0; i < 4; ++i) gl.VertexAttribPointer(6 + i, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), reinterpret_cast<const void*>(std::size_t{16} * i));
    const Part& part = batch.mesh->details[batch.detail].parts[batch.part];
    gl.DrawElementsInstanced(GL_TRIANGLES, static_cast<GLsizei>(part.count), GL_UNSIGNED_INT, reinterpret_cast<const void*>(std::size_t{4} * part.first),
                             static_cast<GLsizei>(batch.instances.size()));
    if (stats != nullptr) {
      ++stats->draw_calls;
      stats->triangles += part.count / 3 * batch.instances.size();
    }
  }

  void draw_batches(const Scene& of, const std::vector<Batch>& batches, const std::map<const Mesh*, std::shared_ptr<const Mesh>>& owners, GLuint surface, bool flipped,
                    FrameStats* stats) {
    for (const Batch& b : batches) {
      const Material& m = *b.material;
      gl.Uniform4f(at(surface, "u_color"), m.color.x, m.color.y, m.color.z, m.alpha);
      gl.Uniform4f(at(surface, "u_specular"), m.specular.x, m.specular.y, m.specular.z, m.shininess);
      gl.Uniform3f(at(surface, "u_glow"), m.glow.x, m.glow.y, m.glow.z);
      gl.Uniform2f(at(surface, "u_repeat"), m.repeat.x, m.repeat.y);
      gl.Uniform1i(at(surface, "u_lit"), m.lit ? 1 : 0);
      gl.Uniform1i(at(surface, "u_mode"), static_cast<int>(m.blend));
      bind(1, GL_TEXTURE_2D, source_texture(of, m.normals, true));
      bind(0, GL_TEXTURE_2D, source_texture(of, m.picture, false));
      if (m.sides == Sides::both) gl.Disable(GL_CULL_FACE);
      else gl.Enable(GL_CULL_FACE);
      gl.CullFace(m.sides == Sides::back ? GL_FRONT : GL_BACK);
      // Meshes turn clockwise seen from outside; mirroring and a flipped picture turn that round.
      gl.FrontFace(b.mirrored != flipped ? GL_CCW : GL_CW);
      if (m.depth_test) gl.Enable(GL_DEPTH_TEST);
      else gl.Disable(GL_DEPTH_TEST);
      gl.DepthMask(m.blend == Blend::replace && m.depth_write ? GL_TRUE : GL_FALSE);
      if (m.blend == Blend::replace) {
        gl.Disable(GL_BLEND);
      } else {
        gl.Enable(GL_BLEND);
        if (m.blend == Blend::alpha) gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        else if (m.blend == Blend::add) gl.BlendFunc(GL_SRC_ALPHA, GL_ONE);
        else gl.BlendFunc(GL_DST_COLOR, GL_ZERO);
      }
      if (m.depth_offset != 0) gl.Enable(GL_POLYGON_OFFSET_FILL);
      else gl.Disable(GL_POLYGON_OFFSET_FILL);
      gl.PolygonOffset(m.depth_offset, m.depth_offset);
      issue(owners.at(b.mesh), b, stats);
    }
  }

  // Bone matrices of all figures in one buffer; the result gives for each model its place, or -1.
  std::vector<int> upload_bones(const Scene& of, const Frame& f, std::map<const Mesh*, std::shared_ptr<const Mesh>>& owners) {
    std::vector<int> first(of.model_states().size(), -1);
    std::vector<float> data;
    const auto add = [&](const std::vector<DrawItem>& items) {
      for (const DrawItem& item : items) {
        const Scene::ModelState& state = of.model_states()[item.model];
        owners.emplace(state.mesh.get(), state.mesh);
        if (first[item.model] >= 0 || state.pose.empty()) continue;
        first[item.model] = static_cast<int>(data.size() / 16);
        for (const Affine& a : state.pose) data.insert(data.end(), {a.x.x, a.x.y, a.x.z, 0, a.y.x, a.y.y, a.y.z, 0, a.z.x, a.z.y, a.z.z, 0, a.origin.x, a.origin.y, a.origin.z, 1});
      }
    };
    add(f.items);
    for (const ShadowFace& face : f.faces) {
      if (face.redraw) add(face.casters);
    }
    fill(bone_buffer, data.data(), data.size() * 4);
    return first;
  }

  void shadow_maps(const Scene& of, const Frame& f, const std::vector<int>& bones, const std::map<const Mesh*, std::shared_ptr<const Mesh>>& owners, FrameStats& stats) {
    const GLuint shadow = program("shadow.glsl");
    gl.BindFramebuffer(GL_FRAMEBUFFER, atlas_frame);
    gl.UseProgram(shadow);
    sampler(shadow, "u_bones", 7);
    gl.Enable(GL_DEPTH_TEST);
    gl.DepthMask(GL_TRUE);
    gl.DepthFunc(GL_LESS);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_CULL_FACE);
    gl.Enable(GL_SCISSOR_TEST);
    gl.Enable(GL_DEPTH_CLAMP);
    gl.Enable(GL_POLYGON_OFFSET_FILL);
    gl.PolygonOffset(1.5F, 2);
    for (const ShadowFace& face : f.faces) {
      if (!face.redraw) {
        ++stats.maps_kept;
        continue;
      }
      ++stats.maps_drawn;
      gl.Viewport(face.x, face.y, face.size, face.size);
      gl.Scissor(face.x, face.y, face.size, face.size);
      gl.Clear(GL_DEPTH_BUFFER_BIT);
      std::vector<Batch> batches;
      batch(of, face.casters, bones, batches, nullptr);
      gl.UniformMatrix4fv(at(shadow, "u_matrix"), 1, GL_FALSE, face.matrix.data());
      // Depth clamping keeps what lies before the near plane of the sun, but lamps must not throw what is behind them.
      for (const Batch& b : batches) issue(owners.at(b.mesh), b, nullptr);
    }
    gl.Disable(GL_SCISSOR_TEST);
    gl.Disable(GL_DEPTH_CLAMP);
    gl.Disable(GL_POLYGON_OFFSET_FILL);
    check("the shadow maps");
  }

  void upload_lights(const Frame& f) {
    std::vector<float> lights;
    for (const std::vector<LightItem>* list : {&f.lights, &f.suns}) {
      for (const LightItem& l : *list) {
        lights.insert(lights.end(), {l.position.x, l.position.y, l.position.z, l.range, l.color.x, l.color.y, l.color.z, l.specular, l.direction.x, l.direction.y, l.direction.z,
                                     l.cone, static_cast<float>(l.kind), static_cast<float>(l.shadow), l.shadow_strength, 0});
      }
    }
    fill(light_buffer, lights.data(), lights.size() * 4);
    std::vector<float> faces;
    const auto side = static_cast<float>(atlas_size);
    for (const ShadowFace& face : f.faces) {
      faces.insert(faces.end(), face.matrix.data(), face.matrix.data() + 16);
      faces.insert(faces.end(), {static_cast<float>(face.x) / side, static_cast<float>(face.y) / side, static_cast<float>(face.size) / side, face.split > 0 ? 1.0F : 0.0F,
                                 face.texel, face.bias, face.split, 0});
    }
    fill(face_buffer, faces.data(), faces.size() * 4);
    fill(tile_buffer, f.tiles.data(), f.tiles.size() * 4);
    fill(index_buffer, f.tile_lights.data(), f.tile_lights.size() * 4);
  }

  void line_vertices(const std::vector<float>& data) {
    gl.BindVertexArray(line_array);
    gl.BindBuffer(GL_ARRAY_BUFFER, lines);
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * 4), data.data(), GL_STREAM_DRAW);
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, nullptr);
  }
  static void add_box(std::vector<float>& data, const Box& box, const int* corners, int count) {
    for (int i = 0; i < count; ++i) {
      const int c = corners[i];
      data.insert(data.end(), {(c & 1) != 0 ? box.high.x : box.low.x, (c & 2) != 0 ? box.high.y : box.low.y, (c & 4) != 0 ? box.high.z : box.low.z});
    }
  }

  // Only the depth of the solid surfaces, so that hidden parts of the world can be found before anything is coloured.
  void depth_only(const Frame& f, const std::vector<Batch>& batches, const std::map<const Mesh*, std::shared_ptr<const Mesh>>& owners) {
    const GLuint depth_program = program("shadow.glsl");
    gl.UseProgram(depth_program);
    sampler(depth_program, "u_bones", 7);
    gl.UniformMatrix4fv(at(depth_program, "u_matrix"), 1, GL_FALSE, f.view_projection.data());
    gl.Enable(GL_DEPTH_TEST);
    gl.DepthMask(GL_TRUE);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_POLYGON_OFFSET_FILL);
    gl.ColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    for (const Batch& b : batches) {
      if (b.material->sides == Sides::both) gl.Disable(GL_CULL_FACE);
      else gl.Enable(GL_CULL_FACE);
      gl.CullFace(b.material->sides == Sides::back ? GL_FRONT : GL_BACK);
      gl.FrontFace(b.mirrored != f.flipped ? GL_CCW : GL_CW);
      issue(owners.at(b.mesh), b, nullptr);
    }
  }

  // The items without those of cells of the world that the surfaces in front of them hide. The cells that were seen in the last
  // frame are drawn into the depth buffer first; then the box of every cell is tested against it. The picture is drawn afterwards,
  // in the same order as without the test, so it is the same.
  std::vector<DrawItem> visible_items(const Scene& of, const Frame& f, const std::vector<int>& bones, const std::map<const Mesh*, std::shared_ptr<const Mesh>>& owners,
                                      FrameStats& stats) {
    std::map<Cell, std::vector<std::size_t>> cells;
    std::vector<DrawItem> first;
    for (std::size_t i = 0; i < f.items.size(); ++i) {
      const Scene::ModelState& state = of.model_states()[f.items[i].model];
      const std::vector<Part>& parts = state.mesh->details[f.items[i].detail].parts;
      // Nothing hides a material without a depth test.
      if (std::any_of(parts.begin(), parts.end(), [&](const Part& part) { return !material_of(of, state, part).depth_test; })) continue;
      const Box& box = state.box;
      const Vec3 half = box.half();
      // Large bodies hide others and are always drawn.
      if (std::max({half.x, half.y, half.z}) > kCell / 2) {
        if (f.items[i].fade >= 1) first.push_back(f.items[i]);
        continue;
      }
      const Vec3 c = box.centre();
      cells[{static_cast<int>(std::floor(clamp(c.x / kCell, -1e6F, 1e6F))), static_cast<int>(std::floor(clamp(c.z / kCell, -1e6F, 1e6F)))}].push_back(i);
    }
    const auto box_of = [&](const std::vector<std::size_t>& members) {
      Box box;
      for (const std::size_t i : members) box.add(of.model_states()[f.items[i].model].box);
      return box;
    };
    const float margin = f.near * 4 + 0.01F;
    for (const auto& [cell, members] : cells) {
      if (visible.count(cell) == 0 && distance(f.eye, box_of(members)) > margin) continue;
      for (const std::size_t i : members) {
        if (f.items[i].fade >= 1) first.push_back(f.items[i]);
      }
    }
    std::vector<Batch> batches, unused;
    batch(of, first, bones, batches, &unused);
    depth_only(f, batches, owners);

    static const int kCube[36] = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
    const GLuint plain = program("line.glsl");
    gl.UseProgram(plain);
    gl.UniformMatrix4fv(at(plain, "u_matrix"), 1, GL_FALSE, f.view_projection.data());
    gl.Disable(GL_CULL_FACE);
    gl.DepthFunc(GL_LEQUAL);
    gl.DepthMask(GL_FALSE);
    std::set<Cell> seen;
    std::vector<char> hidden(f.items.size(), 0);
    for (const auto& [cell, members] : cells) {
      Box box = box_of(members);
      if (distance(f.eye, box) <= margin) {
        seen.insert(cell);
        continue;
      }
      const Vec3 grow = Vec3{1, 1, 1} * (0.01F + length(box.centre() - f.eye) * 1e-4F);
      box.low -= grow;
      box.high += grow;
      std::vector<float> data;
      add_box(data, box, kCube, 36);
      line_vertices(data);
      gl.BeginQuery(GL_ANY_SAMPLES_PASSED, query);
      gl.DrawArrays(GL_TRIANGLES, 0, 36);
      gl.EndQuery(GL_ANY_SAMPLES_PASSED);
      GLuint passed = 0;
      gl.GetQueryObjectuiv(query, GL_QUERY_RESULT, &passed);
      if (passed != 0) {
        seen.insert(cell);
        continue;
      }
      for (const std::size_t i : members) hidden[i] = 1;
      stats.occluded += members.size();
    }
    visible = std::move(seen);
    gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl.DepthFunc(GL_LESS);
    gl.DepthMask(GL_TRUE);
    const float clear_depth = 1;
    gl.ClearBufferfv(GL_DEPTH, 0, &clear_depth);
    std::vector<DrawItem> result;
    for (std::size_t i = 0; i < f.items.size(); ++i) {
      if (hidden[i] == 0) result.push_back(f.items[i]);
    }
    return result;
  }

  void solid_surfaces(const Scene& of, const Frame& f, const RenderOptions& options, const std::vector<int>& bones,
                      const std::map<const Mesh*, std::shared_ptr<const Mesh>>& owners, GLuint surface, std::vector<Batch>& later, FrameStats& stats) {
    const std::vector<DrawItem> items = options.occlusion_culling ? visible_items(of, f, bones, owners, stats) : f.items;
    std::vector<Batch> batches;
    batch(of, items, bones, batches, &later);
    gl.UseProgram(surface);
    draw_batches(of, batches, owners, surface, f.flipped, &stats);
    stats.drawn = items.size();
  }

  void debug_boxes(const Scene& of, const Frame& f) {
    static const int kEdges[24] = {0, 1, 1, 3, 3, 2, 2, 0, 4, 5, 5, 7, 7, 6, 6, 4, 0, 4, 1, 5, 2, 6, 3, 7};
    std::vector<float> models, lamps;
    for (const DrawItem& item : f.items) add_box(models, of.model_states()[item.model].box, kEdges, 24);
    for (const LightItem& l : f.lights) add_box(lamps, {l.position - Vec3{1, 1, 1} * l.range, l.position + Vec3{1, 1, 1} * l.range}, kEdges, 24);
    const GLuint plain = program("line.glsl");
    gl.UseProgram(plain);
    gl.UniformMatrix4fv(at(plain, "u_matrix"), 1, GL_FALSE, f.view_projection.data());
    gl.Enable(GL_DEPTH_TEST);
    gl.DepthMask(GL_FALSE);
    gl.Disable(GL_BLEND);
    for (int i = 0; i < 2; ++i) {
      const std::vector<float>& data = i == 0 ? models : lamps;
      gl.Uniform3f(at(plain, "u_color"), 1, i == 0 ? 1.0F : 0.6F, i == 0 ? 0.2F : 1.0F);
      line_vertices(data);
      gl.DrawArrays(GL_LINES, 0, static_cast<GLsizei>(data.size() / 3));
    }
  }

  void rectangle(GLuint of, float left, float bottom, float right, float top, bool turn) {
    gl.Uniform4f(at(of, "u_rect"), left, bottom, right, top);
    gl.Uniform1i(at(of, "u_turn"), turn ? 1 : 0);
    gl.BindVertexArray(empty_array);
    gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  }

  void resolve(const Frame& f, const RenderOptions& options, GLuint target) {
    const GLuint screen = program("screen.glsl", options.ambient_occlusion ? "OCCLUSION" : "");
    gl.BindFramebuffer(GL_FRAMEBUFFER, target);
    gl.Viewport(0, 0, width, height);
    gl.Disable(GL_DEPTH_TEST);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_CULL_FACE);
    gl.Disable(GL_POLYGON_OFFSET_FILL);
    gl.UseProgram(screen);
    sampler(screen, "u_image", 0);
    bind(0, GL_TEXTURE_2D, color);
    if (options.ambient_occlusion) {
      sampler(screen, "u_depth", 1);
      sampler(screen, "u_normals", 2);
      bind(1, GL_TEXTURE_2D, depth);
      bind(2, GL_TEXTURE_2D, normals);
      gl.UniformMatrix4fv(at(screen, "u_projection"), 1, GL_FALSE, f.projection.data());
      gl.UniformMatrix4fv(at(screen, "u_inverse"), 1, GL_FALSE, f.inverse_projection.data());
      const float view[9] = {f.view.x.x, f.view.x.y, f.view.x.z, f.view.y.x, f.view.y.y, f.view.y.z, f.view.z.x, f.view.z.y, f.view.z.z};
      gl.UniformMatrix3fv(at(screen, "u_view"), 1, GL_FALSE, view);
      gl.Uniform1f(at(screen, "u_radius"), 0.6F);
    }
    rectangle(screen, 0, 0, 1, 1, false);

    if (options.show_shadow_maps) {
      const GLuint maps = program("screen.glsl", "MAPS");
      gl.UseProgram(maps);
      sampler(maps, "u_image", 0);
      bind(0, GL_TEXTURE_2D, atlas);
      gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
      const float h = 0.45F, w = h * static_cast<float>(height) / static_cast<float>(width);
      rectangle(maps, 1 - w, 0, 1, h, false);
      gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    }
    if (!options.text.empty()) {
      const Picture picture = text_picture(options.text, height >= 900 ? 2 : 1);
      const GLuint plain = program("screen.glsl");
      gl.UseProgram(plain);
      sampler(plain, "u_image", 0);
      gl.ActiveTexture(GL_TEXTURE0);
      const GLuint letters = texture(GL_NEAREST, GL_CLAMP_TO_EDGE);
      image(GL_RGBA8, picture.width(), picture.height(), GL_RGBA, GL_UNSIGNED_BYTE, picture.bytes.data());
      gl.Enable(GL_BLEND);
      gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      const float w = static_cast<float>(picture.width()) / static_cast<float>(width);
      const float h = static_cast<float>(picture.height()) / static_cast<float>(height);
      rectangle(plain, 0, 1 - h, w, 1, true);
      gl.DeleteTextures(1, &letters);
      gl.Disable(GL_BLEND);
    }
    check("the screen");
  }
};

Renderer::Renderer(GetProc get, bool check_errors, Report report) : state_(std::make_unique<State>()) {
  State& s = *state_;
  s.check_errors = check_errors;
  s.report = std::move(report);
  Functions& gl = s.gl;
#define LANTHORN_LOAD(type, name)                          \
  gl.name = reinterpret_cast<type>(get("gl" #name));       \
  if (gl.name == nullptr) throw Error("OpenGL has no function gl" #name);
  LANTHORN_GL(LANTHORN_LOAD)
#undef LANTHORN_LOAD
  GLint major = 0, minor = 0;
  gl.GetIntegerv(GL_MAJOR_VERSION, &major);
  gl.GetIntegerv(GL_MINOR_VERSION, &minor);
  if (major * 10 + minor < 33) throw Error("OpenGL 3.3 is needed, found " + std::to_string(major) + "." + std::to_string(minor));
  GLint largest = 0;
  gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &largest);
  s.largest = largest;
  while (s.atlas_size > largest) s.atlas_size /= 2;
  gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
  gl.PixelStorei(GL_PACK_ALIGNMENT, 1);
  gl.GenFramebuffers(1, &s.hdr);
  gl.GenFramebuffers(1, &s.atlas_frame);
  gl.GenFramebuffers(1, &s.out_frame);
  gl.ActiveTexture(GL_TEXTURE0);
  s.atlas = s.texture(GL_LINEAR, GL_CLAMP_TO_EDGE);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  s.image(GL_DEPTH_COMPONENT24, s.atlas_size, s.atlas_size, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
  gl.BindFramebuffer(GL_FRAMEBUFFER, s.atlas_frame);
  gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, s.atlas, 0);
  gl.DrawBuffer(GL_NONE);
  gl.ReadBuffer(GL_NONE);
  gl.GenVertexArrays(1, &s.empty_array);
  gl.GenVertexArrays(1, &s.line_array);
  gl.GenBuffers(1, &s.instances);
  gl.GenBuffers(1, &s.lines);
  s.texture_buffer(&s.light_buffer, &s.light_texture, GL_RGBA32F);
  s.texture_buffer(&s.tile_buffer, &s.tile_texture, GL_RG32UI);
  s.texture_buffer(&s.index_buffer, &s.index_texture, GL_R32UI);
  s.texture_buffer(&s.face_buffer, &s.face_texture, GL_RGBA32F);
  s.texture_buffer(&s.bone_buffer, &s.bone_texture, GL_RGBA32F);
  gl.GenQueries(1, &s.query);
  gl.GenQueries(1, &s.timer);
  s.check("the start");
}

Renderer::~Renderer() {
  State& s = *state_;
  Functions& gl = s.gl;
  for (auto& [key, mesh] : s.meshes) s.drop(mesh);
  for (auto& [key, id] : s.textures) gl.DeleteTextures(1, &id);
  for (auto& [key, id] : s.programs) gl.DeleteProgram(id);
  for (const GLuint id : {s.color, s.normals, s.depth, s.atlas, s.light_texture, s.tile_texture, s.index_texture, s.face_texture, s.bone_texture, s.out_color}) gl.DeleteTextures(1, &id);
  for (const GLuint id : {s.instances, s.lines, s.light_buffer, s.tile_buffer, s.index_buffer, s.face_buffer, s.bone_buffer}) gl.DeleteBuffers(1, &id);
  for (const GLuint id : {s.hdr, s.atlas_frame, s.out_frame}) gl.DeleteFramebuffers(1, &id);
  for (const GLuint id : {s.empty_array, s.line_array}) gl.DeleteVertexArrays(1, &id);
  gl.DeleteQueries(1, &s.query);
  gl.DeleteQueries(1, &s.timer);
}

FrameStats Renderer::draw(const Scene& scene, ObjectId camera, int width, int height, const RenderOptions& options, unsigned target, Pool* pool) {
  State& s = *state_;
  Functions& gl = s.gl;
  FrameStats stats;
  if (width < 1 || height < 1 || width > s.largest || height > s.largest) {
    throw Error("this graphics driver draws pictures of 1 to " + std::to_string(s.largest) + " pixels per side");
  }
  if (s.scene != &scene) reset(), s.scene = &scene;
  ++s.frame;
  auto clock = std::chrono::steady_clock::now();
  const Frame f = plan_frame(scene, camera, {width, height, options.shadows, s.atlas_size}, &s.cache, pool);
  stats.collect_ms = milliseconds(clock);
  stats.objects = f.models;
  stats.seen = f.items.size();
  stats.lights = f.lights.size() + f.suns.size();
  stats.dropped_lights = f.dropped_lights;
  stats.dropped_shadows = f.dropped_shadows;

  s.resize(width, height);
  std::map<const Mesh*, std::shared_ptr<const Mesh>> owners;
  const std::vector<int> bones = s.upload_bones(scene, f, owners);
  s.upload_lights(f);
  stats.sort_ms = milliseconds(clock);
  s.bind(7, GL_TEXTURE_BUFFER, s.bone_texture);
  s.bind(6, GL_TEXTURE_2D, 0);
  s.shadow_maps(scene, f, bones, owners, stats);
  stats.shadow_ms = milliseconds(clock);

  gl.BindFramebuffer(GL_FRAMEBUFFER, s.hdr);
  gl.Viewport(0, 0, width, height);
  gl.DepthMask(GL_TRUE);
  const Vec3 back = f.fog.on ? f.fog.color : f.background;
  const float clear_color[4] = {back.x, back.y, back.z, 1};
  const float clear_normal[4] = {0.5F, 0.5F, 0.5F, 1};
  const float clear_depth = 1;
  gl.ClearBufferfv(GL_COLOR, 0, clear_color);
  gl.ClearBufferfv(GL_COLOR, 1, clear_normal);
  gl.ClearBufferfv(GL_DEPTH, 0, &clear_depth);
  gl.DepthFunc(GL_LESS);

  const GLuint surface = s.program("surface.glsl");
  gl.UseProgram(surface);
  const char* samplers[8] = {"u_picture", "u_bumps", "u_lights", "u_tiles", "u_indices", "u_faces", "u_atlas", "u_bones"};
  for (int i = 0; i < 8; ++i) s.sampler(surface, samplers[i], i);
  s.bind(2, GL_TEXTURE_BUFFER, s.light_texture);
  s.bind(3, GL_TEXTURE_BUFFER, s.tile_texture);
  s.bind(4, GL_TEXTURE_BUFFER, s.index_texture);
  s.bind(5, GL_TEXTURE_BUFFER, s.face_texture);
  s.bind(6, GL_TEXTURE_2D, s.atlas);
  gl.UniformMatrix4fv(s.at(surface, "u_matrix"), 1, GL_FALSE, f.view_projection.data());
  gl.Uniform3i(s.at(surface, "u_grid"), f.tile, f.columns, f.rows);
  gl.Uniform2i(s.at(surface, "u_suns"), static_cast<int>(f.lights.size()), static_cast<int>(f.suns.size()));
  gl.Uniform1i(s.at(surface, "u_soft"), f.shadows == Shadows::soft ? 1 : 0);
  gl.Uniform3f(s.at(surface, "u_eye"), f.eye.x, f.eye.y, f.eye.z);
  gl.Uniform3f(s.at(surface, "u_forward"), f.forward.x, f.forward.y, f.forward.z);
  gl.Uniform3f(s.at(surface, "u_ambient"), f.ambient.x, f.ambient.y, f.ambient.z);
  gl.Uniform4f(s.at(surface, "u_fog"), f.fog.color.x, f.fog.color.y, f.fog.color.z, f.fog.on ? 1.0F : 0.0F);
  gl.Uniform2f(s.at(surface, "u_fog_range"), f.fog.start, f.fog.end);
  std::vector<Batch> later;
  s.solid_surfaces(scene, f, options, bones, owners, surface, later, stats);
  // From back to front; equal depths keep the order of the scene.
  std::stable_sort(later.begin(), later.end(), [](const Batch& a, const Batch& b) { return a.depth > b.depth; });
  if (!later.empty()) {
    const GLenum only_color[] = {GL_COLOR_ATTACHMENT0, GL_NONE};
    gl.DrawBuffers(2, only_color);
    s.draw_batches(scene, later, owners, surface, f.flipped, &stats);
    const GLenum both[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    gl.DrawBuffers(2, both);
  }
  if (options.show_boxes) s.debug_boxes(scene, f);
  gl.DepthMask(GL_TRUE);
  s.check("the picture");
  s.resolve(f, options, target);
  stats.picture_ms = milliseconds(clock);

  // Meshes that no scene holds any more are given back.
  for (auto it = s.meshes.begin(); it != s.meshes.end();) {
    if (it->second.used != s.frame && it->second.mesh.use_count() == 1) {
      s.drop(it->second);
      it = s.meshes.erase(it);
    } else {
      ++it;
    }
  }
  return stats;
}

Picture Renderer::capture(const Scene& scene, ObjectId camera, int width, int height, const RenderOptions& options, FrameStats* stats, Pool* pool) {
  State& s = *state_;
  Functions& gl = s.gl;
  if (width >= 1 && height >= 1 && width <= s.largest && height <= s.largest && (width != s.out_width || height != s.out_height)) {
    gl.DeleteTextures(1, &s.out_color);
    gl.ActiveTexture(GL_TEXTURE0);
    s.out_color = s.texture(GL_NEAREST, GL_CLAMP_TO_EDGE);
    s.image(GL_RGBA8, width, height, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl.BindFramebuffer(GL_FRAMEBUFFER, s.out_frame);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s.out_color, 0);
    s.out_width = width;
    s.out_height = height;
  }
  const FrameStats result = draw(scene, camera, width, height, options, s.out_frame, pool);
  if (stats != nullptr) *stats = result;
  Picture picture(width, height);
  gl.BindFramebuffer(GL_FRAMEBUFFER, s.out_frame);
  gl.ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, picture.bytes.data());
  s.check("reading the picture");
  // OpenGL counts the rows from the bottom; the alpha of a finished picture means nothing.
  const std::size_t row = static_cast<std::size_t>(width) * 4;
  for (int y = 0; y < height / 2; ++y) std::swap_ranges(picture.pixel(0, y), picture.pixel(0, y) + row, picture.pixel(0, height - 1 - y));
  for (std::size_t i = 3; i < picture.bytes.size(); i += 4) picture.bytes[i] = 255;
  return picture;
}

void Renderer::reset() {
  state_->cache.clear();
  state_->visible.clear();
  state_->scene = nullptr;
  for (auto& [key, id] : state_->textures) state_->gl.DeleteTextures(1, &id);
  state_->textures.clear();
}

void Renderer::finish() { state_->gl.Finish(); }

std::string Renderer::description() const {
  const auto text = [&](GLenum name) { return std::string(reinterpret_cast<const char*>(state_->gl.GetString(name))); };
  return text(GL_RENDERER) + ", OpenGL " + text(GL_VERSION);
}

unsigned Renderer::build_program(const std::string& name, const std::vector<std::string>& defines, const ShaderSource& source) {
  return state_->build(name, defines, source);
}

}  // namespace lanthorn
