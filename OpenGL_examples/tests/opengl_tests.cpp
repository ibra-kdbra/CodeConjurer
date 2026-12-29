// Checks of the shaders by their numbers: their outputs are written into a buffer instead of a picture.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <map>
#include <memory>
#include <sstream>

#include "kit/context.h"
#include "kit/error.h"
#include "kit/gpu.h"
#include "kit/heightgrid.h"
#include "kit/noise.h"
#include "kit/program.h"
#include "lod_terrain/rings.h"

namespace {

using glm::vec2;
using glm::vec3;
using glm::vec4;

struct OpenGL : testing::Test {
  void SetUp() override {
    if (!context && problem.empty()) {
      try {
        context = std::make_unique<kit::Offscreen>(kit::ContextWish{"tests", 4, 0, false});
      } catch (const kit::Error& error) {
        problem = error.what();
      }
    }
    if (!context) GTEST_SKIP() << "no OpenGL without a display: " << problem;
  }
  void TearDown() override {
    if (context) {
      EXPECT_NO_THROW(kit::checkErrors("in the test"));
    }
  }
  static inline std::unique_ptr<kit::Offscreen> context;
  static inline std::string problem;
};
struct Program : OpenGL {};
struct Grass : OpenGL {};
struct Snow : OpenGL {};
struct Fire : OpenGL {};
struct RingShader : OpenGL {};
struct Material : OpenGL {};
struct Tessellation : OpenGL {};
struct Noise : OpenGL {};

// Finds shaders in `own`, in the folder of the example, and in the common part.
using Files = std::map<std::string, std::string>;
kit::ShaderLoader loader(const std::string& example, const Files& own = {}) {
  return [=](const std::string& name) {
    if (const auto found = own.find(name); found != own.end()) return found->second;
    for (const std::string& folder : {example + "/shaders/", std::string("kit/glsl/")}) {
      std::ifstream in(std::string(SOURCE_FOLDER) + "/" + folder + name);
      std::ostringstream text;
      if (in) {
        text << in.rdbuf();
        return text.str();
      }
    }
    throw kit::Error("there is no shader '" + name + "'");
  };
}

// Runs the program without a picture. The result has `floats` numbers for every corner that comes out.
std::vector<float> record(kit::Program& program, GLenum mode, GLenum comesOut, int corners, int copies, size_t floats,
                          size_t cornersOut, const kit::VertexArray* array = nullptr) {
  const kit::VertexArray empty = kit::VertexArray::make();
  (array ? *array : empty).bind();
  kit::Buffer buffer(GL_ARRAY_BUFFER);
  std::vector<float> values(floats * cornersOut);
  buffer.fill(values, GL_STREAM_READ);
  glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer.id());
  // Without a window there is nothing to draw into, and OpenGL insists on it even if nothing is drawn.
  kit::Target target({GL_RGBA8}, false);
  target.resize({1, 1});
  target.use();
  GLuint query = 0, written = 0;
  glGenQueries(1, &query);
  program.prepare();
  glEnable(GL_RASTERIZER_DISCARD);
  glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, query);
  glBeginTransformFeedback(comesOut);
  glDrawArraysInstanced(mode, 0, corners, copies);
  glEndTransformFeedback();
  glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
  glDisable(GL_RASTERIZER_DISCARD);
  glGetQueryObjectuiv(query, GL_QUERY_RESULT, &written);
  glDeleteQueries(1, &query);
  glBindBuffer(GL_ARRAY_BUFFER, buffer.id());
  glGetBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(values.size() * sizeof(float)), values.data());
  glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
  glBindVertexArray(0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  values.resize(std::min(values.size(), written * (comesOut == GL_TRIANGLES ? 3 : 1) * floats));
  return values;
}

vec3 vec3At(const std::vector<float>& values, size_t index, size_t floats = 3, size_t offset = 0) {
  const float* v = &values.at(index * floats + offset);
  return {v[0], v[1], v[2]};
}

// ---------------------------------------------------------------- programs

const char* kVertex = "#version 330 core\nuniform mat4 m;\nlayout(location = 0) in vec3 position;\nvoid main() { gl_Position = m * vec4(position, 1); }\n";
const char* kFragment = "#version 330 core\nuniform vec3 paint;\nuniform float list[3];\nuniform sampler2D picture;\nout vec4 c;\n"
                        "void main() { c = vec4(paint * list[0] * list[1] * list[2], 1) + texture(picture, vec2(0)); }\n";

std::string messageOf(const std::function<void()>& action) {
  try {
    action();
  } catch (const kit::Error& error) {
    return error.what();
  }
  return "no error";
}

TEST_F(Program, MessagesNameFileAndLine) {
  const std::string end = "void main() { gl_Position = vec4(helper(), 0, 0, 1); }\n";
  const std::string good = "float helper() { return 1.0; }\n";
  auto message = [](const std::string& vertex, const std::string& part) {
    return messageOf([&] { kit::Program({"a.vert", "b.frag"}, loader("", {{"a.vert", vertex}, {"part.glsl", part}, {"b.frag", kFragment}})); });
  };
  const std::string head = "#version 330 core\n#include \"part.glsl\"\n";
  EXPECT_NE(message(head + end, "// one\n\nfloat helper() { return wrong; }\n").find("part.glsl:3: "), std::string::npos);
  EXPECT_NE(message(head + "\nfloat x = wrong;\n" + end, good).find("a.vert:4: "), std::string::npos);
  EXPECT_NE(message("#version 330 core\n#include \"none.glsl\"\n" + end, good).find("no shader 'none.glsl'"), std::string::npos);
  EXPECT_NE(message("#version 330 core\nfloat helper();\n" + end, good).find("a.vert"), std::string::npos);
  EXPECT_NE(messageOf([] { kit::Program({"a.text"}, loader("", {{"a.text", ""}})); }).find("unknown kind"), std::string::npos);
}

TEST_F(Program, FilesAreIncludedOnce) {
  const Files files = {{"a.vert", "#version 330 core\n#include \"p.glsl\"\n#include \"q.glsl\"\nvoid main() { gl_Position = vec4(p + q); }\n"},
                       {"p.glsl", "#include \"q.glsl\"\nconst float p = q;\n"},
                       {"q.glsl", "#include \"p.glsl\"\nconst float q = 1.0;\n"},  // a circle
                       {"b.frag", "#version 330 core\nout vec4 c;\nvoid main() { c = vec4(1); }\n"}};
  EXPECT_NO_THROW(kit::Program({"a.vert", "b.frag"}, loader("", files)));
}

TEST_F(Program, MistakesAreNotSilent) {
  kit::Program program({"a.vert", "b.frag"}, loader("", {{"a.vert", kVertex}, {"b.frag", kFragment}}));
  const kit::Mesh mesh(kit::box(vec3(1)));
  kit::Texture flat(GL_TEXTURE_2D), solid(GL_TEXTURE_3D);
  EXPECT_NE(messageOf([&] { program.set("piant", vec3(1)); }).find("'piant'"), std::string::npos);
  EXPECT_NE(messageOf([&] { program.set("paint", 1.0f); }).find("another type"), std::string::npos);
  EXPECT_NE(messageOf([&] { program.set("picture", solid); }).find("another type"), std::string::npos);
  EXPECT_NE(messageOf([&] { program.set("paint", std::vector<vec3>(4)); }).find("needs 1 values, not 4"), std::string::npos);
  EXPECT_THROW(program.set("list", 1.0f), kit::Error);
  program.set("m", glm::mat4(1)).set("paint", vec3(1));
  EXPECT_NE(messageOf([&] { mesh.draw(program); }).find("never set"), std::string::npos);
}

TEST_F(Program, MissingInputIsNoticed) {
  kit::Program program({"a.vert", "plain.frag"}, loader("", {{"a.vert", "#version 330 core\nlayout(location = 9) in vec3 far;\nvoid main() { gl_Position = vec4(far, 1); }\n"}}));
  program.set("paint", vec3(1));
  EXPECT_NE(messageOf([&] { kit::drawBare(program, GL_TRIANGLES, 3); }).find("input 'far'"), std::string::npos);
}

TEST_F(Program, ReloadKeepsValuesOrTheOldProgram) {
  const std::string head = "#version 330 core\nout vec4 c;\nuniform vec3 paint;\n";
  Files files = {{"b.frag", head + "uniform float part;\nvoid main() { c = vec4(paint * part, 1); }\n"}};
  kit::Program program({"fullscreen.vert", "b.frag"}, loader("", files));
  kit::Target target({GL_RGBA8}, false);
  target.resize({4, 4});
  target.use();
  auto red = [&] {
    kit::drawFullscreen(program);
    return int(kit::readPixels({4, 4}).at(1, 1)[0]);
  };
  program.set("paint", vec3(1, 0, 0)).set("part", 0.2f);
  EXPECT_EQ(red(), 51);

  // Broken shaders, and shaders that need more than the example gives.
  files["b.frag"] = "#version 330 core\nmistake\n";
  EXPECT_THROW(program.reload(loader("", files)), kit::Error);
  files["b.frag"] = head + "uniform float fresh;\nvoid main() { c = vec4(paint * fresh, 1); }\n";
  EXPECT_NE(messageOf([&] { program.reload(loader("", files)); }).find("'fresh'"), std::string::npos);
  files["b.frag"] = head + "uniform vec2 part;\nvoid main() { c = vec4(paint * part.x, 1); }\n";
  EXPECT_THROW(program.reload(loader("", files)), kit::Error);
  EXPECT_EQ(red(), 51);

  // A value that is no longer used can still be set, and counts again when it comes back.
  files["b.frag"] = head + "void main() { c = vec4(paint, 1); }\n";
  program.reload(loader("", files));
  EXPECT_EQ(red(), 255);
  EXPECT_NO_THROW(program.set("part", 0.4f));
  files["b.frag"] = head + "uniform float part;\nvoid main() { c = vec4(paint * part, 1); }\n";
  program.reload(loader("", files));
  EXPECT_EQ(red(), 102);
}

// ---------------------------------------------------------------- noise on the graphics card

TEST_F(Noise, IsSmoothAndStaysBetweenZeroAndOne) {
  const Files files = {{"n.vert", "#version 330 core\n#include \"noise.glsl\"\nuniform vec3 from, way;\nout float value;\n"
                                  "void main() { value = valueNoise(from + way * float(gl_VertexID)); gl_Position = vec4(value); }\n"}};
  kit::Program program({"n.vert"}, loader("", files), {"value"});
  for (const vec3 from : {vec3(-3.3f, 0.2f, 0.7f), vec3(-0.0004f, -2, 5), vec3(900, -900, 0.5f)}) {
    program.set("from", from).set("way", vec3(0.0011f, 0.0007f, -0.0013f));
    const std::vector<float> values = record(program, GL_POINTS, GL_POINTS, 6000, 1, 1, 6000);
    ASSERT_EQ(values.size(), 6000u);
    for (size_t i = 0; i < values.size(); ++i) {
      ASSERT_GE(values[i], 0);
      ASSERT_LE(values[i], 1);
      if (i > 0) {
        ASSERT_LT(std::abs(values[i] - values[i - 1]), 0.012f) << i;
      }
    }
    EXPECT_GT(*std::max_element(values.begin(), values.end()) - *std::min_element(values.begin(), values.end()), 0.3f);
  }
}

// ---------------------------------------------------------------- grass

struct Meadow {
  explicit Meadow(std::vector<std::string> files) : program(std::move(files), loader("grass"), {"place"}) {
    program.set("blades", kBlades).set("eye", vec3(0, 3, 20)).set("thinnest", 0.0f).set("clipFromWorld", glm::mat4(1));
  }
  static constexpr int kBlades = 900;
  kit::Program program;
};

TEST_F(Grass, RootsStandStillAndTipsMoveMost) {
  Meadow meadow({"copies.vert"});
  auto at = [&](float time) {
    meadow.program.set("time", time);
    std::vector<vec3> places;
    // Points, because the strips would be cut into triangles.
    const std::vector<float> values = record(meadow.program, GL_POINTS, GL_POINTS, 7, Meadow::kBlades, 3, 7 * Meadow::kBlades);
    for (size_t i = 0; i < values.size() / 3; ++i) places.push_back(vec3At(values, i));
    return places;
  };
  const std::vector<vec3> before = at(0.5f), after = at(1.9f);
  ASSERT_EQ(before.size(), size_t(7 * Meadow::kBlades));
  double way[4] = {};
  for (size_t i = 0; i < before.size(); ++i) {
    const float moved = glm::distance(before[i], after[i]);
    if (i % 7 < 2) {
      ASSERT_EQ(moved, 0) << "a root moves";
      ASSERT_LT(std::max(std::abs(before[i].x), std::abs(before[i].z)), 28.1f);
    }
    way[(i % 7) / 2] += moved * (i % 7 == 6 ? 2 : 1);
  }
  EXPECT_GT(way[1], 0);
  EXPECT_GT(way[2], 2 * way[1]);
  EXPECT_GT(way[3], 1.5 * way[2]);
}

TEST_F(Grass, BothWaysMakeTheSameBlades) {
  Meadow copies({"copies.vert"}), geometry({"root.vert", "grow.geom"});
  copies.program.set("time", 1.0f);
  geometry.program.set("time", 1.0f);
  const size_t corners = 15 * Meadow::kBlades;  // five triangles each
  const auto a = record(copies.program, GL_TRIANGLE_STRIP, GL_TRIANGLES, 7, Meadow::kBlades, 3, corners);
  const auto b = record(geometry.program, GL_POINTS, GL_TRIANGLES, Meadow::kBlades, 1, 3, corners);
  ASSERT_EQ(a.size(), corners * 3);
  ASSERT_EQ(b.size(), corners * 3);
  for (size_t triangle = 0; triangle < corners / 3; ++triangle) {
    const vec3 one = vec3At(a, triangle * 3) + vec3At(a, triangle * 3 + 1) + vec3At(a, triangle * 3 + 2);
    const vec3 two = vec3At(b, triangle * 3) + vec3At(b, triangle * 3 + 1) + vec3At(b, triangle * 3 + 2);
    ASSERT_LT(glm::distance(one, two), 1e-3f) << triangle;
  }
}

// ---------------------------------------------------------------- particles

TEST_F(Snow, ReachesTheGroundAndIsSpreadEvenly) {
  kit::Program program({"snow.vert"}, loader("particles"), {"place"});
  program.set("clipFromWorld", glm::mat4(1)).set("right", vec3(0)).set("up", vec3(0));
  const int flakes = 2000;
  std::vector<bool> landed(size_t(flakes), false);
  for (float time = 0; time < 16; time += 0.1f) {
    program.set("time", time);
    const std::vector<float> values = record(program, GL_POINTS, GL_POINTS, 1, flakes, 3, size_t(flakes));
    int fields[4][4] = {}, heights[3] = {};
    for (size_t i = 0; i < size_t(flakes); ++i) {
      const vec3 place = vec3At(values, i);
      ASSERT_GE(place.y, 0) << "a flake is below the ground";
      ASSERT_LE(place.y, 9);
      if (place.y < 0.001f) landed[i] = true;
      const int x = int((place.x + 13.5f) / 27 * 4), z = int((place.z + 12.5f) / 25 * 4);
      if (x >= 0 && x < 4 && z >= 0 && z < 4) ++fields[z][x];
      ++heights[std::min(int(place.y / 3), 2)];
    }
    for (const auto& row : fields)
      for (const int count : row) ASSERT_GT(count, flakes / 16 / 2) << "at " << time << " seconds";
    for (const int count : heights) ASSERT_GT(count, flakes / 6) << "at " << time << " seconds";
  }
  EXPECT_GE(std::count(landed.begin(), landed.end(), true), flakes * 95 / 100);
}

TEST_F(Fire, BecomesNarrowerAndDarkerWithHeight) {
  // With this matrix and without a size the place on the screen is the place in the scene.
  kit::Program program({"fire.vert"}, loader("particles"), {"gl_Position", "light"});
  program.set("clipFromWorld", glm::mat4(1)).set("right", vec3(0)).set("up", vec3(0)).set("glow", 1.0f).set("time", 7.3f);
  const size_t flames = 4000;
  const std::vector<float> values = record(program, GL_POINTS, GL_POINTS, 1, int(flames), 7, flames);
  double width[3] = {}, light[3] = {}, count[3] = {};
  for (size_t i = 0; i < flames; ++i) {
    const vec3 place = vec3At(values, i, 7), tint = vec3At(values, i, 7, 4);
    const int part = std::min(int(place.y), 2);
    width[part] += std::hypot(place.x, place.z);
    light[part] += tint.r + tint.g + tint.b;
    ++count[part];
  }
  for (int part = 0; part < 3; ++part) {
    ASSERT_GT(count[part], 50);
    width[part] /= count[part];
    light[part] /= count[part];
  }
  EXPECT_LT(width[1], width[0] * 0.8);
  EXPECT_LT(width[2], width[1] * 0.9);
  EXPECT_LT(light[1], light[0] * 0.8);
  EXPECT_LT(light[2], light[1] * 0.6);
}

// ---------------------------------------------------------------- lod_terrain

TEST_F(RingShader, PutsCornersWhereTheCalculationExpectsThem) {
  const int extent = 128;
  const kit::Noise noise(3);
  const kit::HeightGrid ground(extent + 1, extent + 1, 1, [&](float x, float z) { return 9 * noise.at(x * 0.2, z * 0.2); });
  kit::Program program({"rings.vert"}, loader("lod_terrain"), {"place", "gridPlace"});
  kit::Texture heights(GL_TEXTURE_2D);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, extent + 1, extent + 1, 0, GL_RED, GL_FLOAT, ground.heights().data());
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  program.set("clipFromWorld", glm::mat4(1)).set("heights", heights).set("extent", float(extent));

  Rings rings(extent);
  for (const vec2 camera : {vec2(64, 64), vec2(3.3f, 100.9f), vec2(127.2f, 0)}) {
    rings.follow(camera);
    program.set("centre", rings.centre());
    kit::VertexArray array = kit::VertexArray::make();
    kit::Buffer buffer(GL_ARRAY_BUFFER);
    buffer.fill(rings.corners());
    array.floats(buffer, 0, 3, sizeof(vec3), 0);
    const size_t count = rings.corners().size();
    const std::vector<float> values = record(program, GL_POINTS, GL_POINTS, int(count), 1, 5, count, &array);
    ASSERT_EQ(values.size(), count * 5);
    for (size_t i = 0; i < count; ++i) {
      const vec2 wanted = Rings::settle(rings.corners()[i], rings.centre(), float(extent));
      ASSERT_NEAR(values[i * 5 + 3], wanted.x, 2e-3);
      ASSERT_NEAR(values[i * 5 + 4], wanted.y, 2e-3);
      ASSERT_NEAR(values[i * 5 + 1], ground.at(wanted.x - float(extent) / 2, wanted.y - float(extent) / 2), 0.02);
    }
  }
}

// ---------------------------------------------------------------- pbr_lighting

// One pixel for every pair of roughness (x) and angle of the eye (y): the light that comes back when
// light of strength 1 arrives from everywhere.
std::vector<vec4> furnace(const vec3& base, float metal, glm::ivec2 size) {
  const Files files = {{"furnace.frag", R"(#version 330 core
#include "material.glsl"
uniform vec3 base;
uniform float metal;
in vec2 uv;
out vec4 sum;
void main() {
  float rough = mix(0.3, 1.0, uv.x), high = mix(0.05, 1.55, uv.y);
  vec3 toEye = vec3(cos(high), sin(high), 0);
  sum = vec4(0, 0, 0, 1);
  const int rows = 96, columns = 192;
  for (int row = 0; row < rows; ++row)
    for (int column = 0; column < columns; ++column) {
      // Equal steps of the height are equal areas of the sphere.
      float y = (float(row) + 0.5) / float(rows), around = (float(column) + 0.5) / float(columns) * 2.0 * kPi;
      vec3 toLight = vec3(sqrt(1.0 - y * y) * cos(around), y, sqrt(1.0 - y * y) * sin(around));
      sum.rgb += sentToEye(vec3(0, 1, 0), toEye, toLight, base, metal, rough);
    }
  sum.rgb *= 2.0 * kPi / float(rows * columns);
})"}};
  kit::Program program({"fullscreen.vert", "furnace.frag"}, loader("pbr_lighting", files));
  kit::Target target({GL_RGBA32F}, false);
  target.resize(size);
  target.use();
  glDisable(GL_DEPTH_TEST);
  program.set("base", base).set("metal", metal);
  kit::drawFullscreen(program);
  std::vector<vec4> values(size_t(size.x * size.y));
  glReadPixels(0, 0, size.x, size.y, GL_RGBA, GL_FLOAT, values.data());
  return values;
}

TEST_F(Material, NeverSendsMoreLightThanItGets) {
  for (const float metal : {0.0f, 0.5f, 1.0f}) {
    float least = 9;
    for (const vec4& sum : furnace(vec3(1), metal, {6, 6})) {
      EXPECT_LE(std::max({sum.r, sum.g, sum.b}), 1.005f) << "metal " << metal;
      EXPECT_TRUE(std::isfinite(sum.r));
      least = std::min(least, sum.r);
    }
    EXPECT_GT(least, 0.25f) << "metal " << metal;
  }
}

TEST_F(Material, BlackPlasticMirrorsMoreAtAFlatAngle) {
  const std::vector<vec4> sums = furnace(vec3(0), 0, {2, 8});
  EXPECT_LT(sums[7 * 2].r, 0.06f);                 // from above about four percent
  EXPECT_GT(sums[0].r, 3 * sums[7 * 2].r);         // nearly from the side
  for (const vec4& sum : furnace(vec3(1, 0.5f, 0), 1, {4, 4})) EXPECT_GT(sum.r, sum.g);  // metal has a coloured mirror
}

// ---------------------------------------------------------------- tessellation

TEST_F(Tessellation, SurfaceHasNoGapsAndExactNormals) {
  kit::Program program({"patch.vert", "patch.tesc", "patch.tese"}, loader("tessellation_shader"), {"place", "normal"});
  const kit::MeshData plane = kit::plane(12, 12, 3, 3);
  std::vector<vec3> corners;
  for (const uint32_t index : plane.indices) corners.push_back(plane.vertices[index].position);
  kit::VertexArray array = kit::VertexArray::make();
  kit::Buffer buffer(GL_ARRAY_BUFFER);
  buffer.fill(corners);
  array.floats(buffer, 0, 3, sizeof(vec3), 0);
  glPatchParameteri(GL_PATCH_VERTICES, 3);
  program.set("clipFromWorld", glm::mat4(1)).set("time", 0.8f);

  size_t fewest = SIZE_MAX, most = 0;
  for (int level = 0; level <= 9; ++level)
    for (const vec3 eye : {vec3(0, 5, 10), vec3(-6, 1, -6), vec3(1, 0.5f, 0)}) {
      program.set("fixedLevel", level).set("eye", eye);
      const std::vector<float> values = record(program, GL_PATCHES, GL_TRIANGLES, int(corners.size()), 1, 6, 400000, &array);
      const size_t count = values.size() / 6;
      ASSERT_GT(count, 0u);
      if (level == 0) {
        fewest = std::min(fewest, count);
        most = std::max(most, count);
      }
      std::map<std::tuple<int, int, int>, int> places;
      std::map<std::pair<int, int>, int> edges;
      std::vector<vec3> byNumber;
      std::vector<int> number;
      for (size_t i = 0; i < count; ++i) {
        const vec3 place = vec3At(values, i, 6);
        const auto key = std::tuple{int(std::lround(place.x * 2000)), int(std::lround(place.y * 200)), int(std::lround(place.z * 2000))};
        // Rounding may cut between two equal places; therefore the neighbours are tried as well.
        int found = -1;
        for (int d = 0; d < 27 && found < 0; ++d) {
          const auto near = places.find({std::get<0>(key) + d % 3 - 1, std::get<1>(key) + d / 3 % 3 - 1, std::get<2>(key) + d / 9 - 1});
          if (near != places.end()) found = near->second;
        }
        if (found < 0) {
          found = int(byNumber.size());
          places[key] = found;
          byNumber.push_back(place);
        }
        number.push_back(found);
      }
      for (size_t i = 0; i < count; i += 3)
        for (size_t j = 0; j < 3; ++j) ++edges[{number[i + j], number[i + (j + 1) % 3]}];
      for (const auto& [edge, times] : edges) {
        ASSERT_EQ(times, 1) << "level " << level;
        if (edges.count({edge.second, edge.first})) continue;
        const vec3 a = byNumber[size_t(edge.first)], b = byNumber[size_t(edge.second)];
        const bool border = (std::abs(a.x) > 5.999f && a.x == b.x) || (std::abs(a.z) > 5.999f && a.z == b.z);
        ASSERT_TRUE(border) << "gap at " << a.x << " " << a.z << ", level " << level;
      }
      // The normal is the one of the sum of two sine waves, by differences of its formula.
      auto height = [](float x, float z) { return 0.55f * std::sin(0.95f * x + 0.72f) + 0.35f * std::sin(1.25f * z - 0.56f); };
      for (size_t i = 0; i < count; i += 7) {
        const vec3 place = vec3At(values, i, 6), normal = vec3At(values, i, 6, 3);
        ASSERT_NEAR(place.y, height(place.x, place.z), 1e-4);
        const float e = 0.01f;
        const vec3 wanted = glm::normalize(vec3(height(place.x - e, place.z) - height(place.x + e, place.z), 2 * e,
                                                height(place.x, place.z - e) - height(place.x, place.z + e)));
        ASSERT_LT(glm::distance(normal, wanted), 0.01f);
      }
    }
  EXPECT_GT(most, 2 * fewest) << "the distance does not matter";
}

// ---------------------------------------------------------------- keys

TEST(Keyboard, LettersFollowTheLayout) {
  using namespace kit;
  // Codes of GLFW: the places of the keys on an American keyboard.
  EXPECT_EQ(keyFromLayout('Y', "z"), 'Z');  // German
  EXPECT_EQ(keyFromLayout('Q', "a"), 'A');  // French
  EXPECT_EQ(keyFromLayout('W', "\xd1\x86"), 'W');  // Cyrillic: no Latin letter, so the place counts
  EXPECT_EQ(keyFromLayout('1', "&"), '1');  // French digits need Shift
  EXPECT_EQ(keyFromLayout(321, "1"), '1');  // number pad
  EXPECT_EQ(keyFromLayout(334, "+"), '+');
  EXPECT_EQ(keyFromLayout(333, nullptr), '-');
  EXPECT_EQ(keyFromLayout('=', "="), '+');
  EXPECT_EQ(keyFromLayout(']', "+"), '+');  // German
  EXPECT_EQ(keyFromLayout(32, nullptr), Space);
  EXPECT_EQ(keyFromLayout(256, nullptr), Escape);
  EXPECT_EQ(keyFromLayout(263, nullptr), Left);
  EXPECT_EQ(keyFromLayout(280, nullptr), 0);  // caps lock
  EXPECT_EQ(keyFromLayout(-1, nullptr), 0);
}

}  // namespace
