// Scene, model, animation and picture files, also damaged ones; and the command line.
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <unistd.h>

#include <csignal>
#include <filesystem>

#include <cmath>
#include <cstdlib>

#include "bytes.h"
#include "lanthorn/builtin.h"
#include "lanthorn/files.h"
#include "lanthorn/picture.h"
#include "lanthorn/scene_file.h"
#include "lanthorn/shader_text.h"
#include "options.h"

using namespace lanthorn;

namespace {

const char* const kExample = R"({ "format": "lanthorn-scene", "version": 1,
  "camera": { "position": [0, 2, -8], "yaw": 0, "pitch": 5, "fov": 45 },
  "ambient": [0.1, 0.1, 0.1],
  "materials": { "clay": { "color": [0.8, 0.4, 0.3], "specular": [0.2, 0.2, 0.2], "shininess": 16 } },
  "objects": [
    { "name": "floor", "mesh": { "shape": "box", "size": [20, 1, 20] }, "position": [0, -0.5, 0], "material": "clay", "static": true },
    { "name": "lamp", "light": "point", "position": [0, 2, 0], "range": 10, "color": [1, 1, 1], "shadows": true } ] })";

std::string message_of(const std::function<void()>& work) {
  try {
    work();
  } catch (const Error& error) {
    return error.what();
  }
  return "no error";
}
std::string parse_error(const std::string& text) {
  return message_of([&] { parse_scene(text, "s.json", "."); });
}
std::string wrap(const std::string& members) { return R"({"format":"lanthorn-scene","version":1,)" + members + "}"; }

TEST(SceneFile, ExampleLoadsAndSavesTheSameBytes) {
  const Scene scene = parse_scene(kExample, "s.json", ".");
  EXPECT_EQ(scene.size(), 3U);
  ASSERT_TRUE(scene.view());
  const std::string once = scene_to_json(scene);
  EXPECT_EQ(scene_to_json(parse_scene(once, "s.json", ".")), once);
  const std::string binary = scene_to_binary(scene);
  EXPECT_EQ(scene_to_binary(parse_scene(binary, "s.bin", ".")), binary);
}

TEST(SceneFile, EverythingThatCanBeSetSurvives) {
  Scene scene = make_builtin("crowd", 3);
  const ObjectId camera = scene.view();
  Camera c = scene.camera(camera);
  c.flipped = true, c.parallel = true, c.near = -3, c.height = 7;
  scene.set_camera(camera, c);
  scene.set_limits({{-1, -2, -3}, {4, 5, 6}});
  for (const ObjectId id : scene.all()) {
    if (scene.players(id).empty()) continue;
    std::vector<Player> players = scene.players(id);
    players[0].weight = 0.3F, players[0].loops = false, players[0].time = 1.0 / 3, players[0].weights = {{"head", 0.25F}};
    scene.set_players(id, players);
  }
  const std::string once = scene_to_json(scene);
  const Scene loaded = parse_scene(once, "s.json", ".");
  EXPECT_EQ(scene_to_json(loaded), once);
  EXPECT_TRUE(loaded.camera(loaded.view()).flipped);
  EXPECT_EQ(loaded.camera(loaded.view()).near, -3);
  EXPECT_EQ(loaded.limits().high, (Vec3{4, 5, 6}));
}

TEST(SceneFile, WarningsAndErrorsNameThePlace) {
  std::vector<std::string> warnings;
  LoadOptions options;
  options.report = [&](const std::string& w) { warnings.push_back(w); };
  const Scene scene = parse_scene(wrap(R"("objects":[{"postion":[1,0,0]},{"type":"portal","children":[{}]}])"), "s.json", ".", options);
  EXPECT_EQ(scene.size(), 1U);
  ASSERT_EQ(warnings.size(), 2U);
  EXPECT_NE(warnings[0].find("objects[0].postion: unknown, did you mean position?"), std::string::npos);
  EXPECT_NE(parse_error(wrap(R"("ambient":"red")")).find("must be"), std::string::npos);
  EXPECT_NE(parse_error("{\n  \"format\": }").find("line 2"), std::string::npos);
  EXPECT_NE(parse_error(wrap("\"objects\":[]") + "x").find("line"), std::string::npos);
  EXPECT_NE(parse_error(wrap(R"("objects":[{"mesh":"none"}])")).find("no mesh"), std::string::npos);
  EXPECT_NE(parse_error(wrap(R"("objects":[{"light":"spot","angle":180}])")), "no error");
  EXPECT_NE(parse_error(wrap(R"("meshes":{"a":{"file":"../x.obj"}})")), "no error");
  EXPECT_NE(parse_error(wrap(R"("meshes":{"a":{"file":"x.obj"}})")).find("missing"), std::string::npos);
  EXPECT_NE(parse_error(std::string(100000, '[')), "no error");
  EXPECT_NE(parse_error(wrap(R"("limits":{"low":[1,0,0],"high":[0,1,1]})")).find("limits"), std::string::npos);
  options.replace_missing = true;
  warnings.clear();
  parse_scene(wrap(R"("meshes":{"a":{"file":"x.obj"}})"), "s.json", ".", options);
  EXPECT_EQ(warnings.size(), 1U);
}

TEST(SceneFile, EveryCutAndEveryChangedByteIsRefused) {
  const std::string binary = scene_to_binary(parse_scene(kExample, "s.json", "."));
  for (std::size_t n = 0; n < binary.size(); n += 7) EXPECT_NE(parse_error(binary.substr(0, n)), "no error") << n;
  for (std::size_t i = 0; i < binary.size(); i += 5) {
    std::string bad = binary;
    bad[i] = static_cast<char>(bad[i] ^ 0x20);
    EXPECT_NE(parse_error(bad), "no error") << i;
  }
  EXPECT_NE(parse_error(binary + "x"), "no error");
  // Text files may be damaged in any way; they must end in a result or an Error.
  const std::string text = scene_to_json(parse_scene(kExample, "s.json", "."));
  Random random(11);
  for (int i = 0; i < 10000; ++i) {
    std::string bad = text;
    bad[random.below(static_cast<std::uint32_t>(bad.size()))] = "0123456789-.e[]{}\",:x"[random.below(21)];
    parse_error(bad);
  }
}

ModelFile obj(const std::string& text) {
  return read_model(text, "m.obj", [](const std::string&) { return std::string("newmtl red paint\nKd 1 0 0\n"); }, {});
}

TEST(Models, ObjPolygonsNegativeNumbersAndNames) {
  const ModelFile m = obj("mtllib m.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nusemtl red paint\nf -4 -3 -2 -1\n");
  EXPECT_EQ(m.mesh.triangles(0), 2U);
  EXPECT_EQ(m.materials[0].color, (Vec3{1, 0, 0}));
  // Seen from +z in the right-handed file, that is from -z here.
  EXPECT_NEAR(m.mesh.vertices[0].normal.z, -1, 1e-5);
  const ModelFile again = obj(write_obj(m, "m.mtl"));
  EXPECT_EQ(again.mesh.triangles(0), 2U);
  EXPECT_NEAR(again.mesh.vertices[0].normal.z, -1, 1e-5);
  for (const char* bad : {"v 0 0\n", "v 0 0 nan\n", "f 1 2 3\n", "v 0 0 0\nf 1 1 2\n", "", "v 1x 0 0\n"}) EXPECT_THROW(obj(bad), Error) << bad;
}

// The box of the specification: 24 vertices of mask 139, 36 indices of 2 bytes, no bones.
std::string binary_box() {
  std::string out = "UMDL";
  const auto u = [&](std::uint32_t v) { put(out, v); };
  const auto f = [&](float v) { put(out, v); };
  u(1), u(24), u(139), u(0), u(0);
  Shape shape;
  const Mesh box = make_shape(shape);
  for (const Vertex& v : box.vertices) {
    for (const float x : {v.position.x, v.position.y, v.position.z, v.normal.x, v.normal.y, v.normal.z, v.uv.x, v.uv.y, 1.0F, 0.0F, 0.0F, 1.0F}) f(x);
  }
  u(1), u(36), u(2);
  for (const std::uint32_t i : box.indices) put(out, static_cast<std::uint16_t>(i));
  u(1), u(0), u(1), f(0), u(0), u(0), u(0), u(0), u(36);
  u(0), u(0);
  for (const float x : {-0.5F, -0.5F, -0.5F, 0.5F, 0.5F, 0.5F, 0.0F, 0.0F, 0.0F}) f(x);
  return out;
}

ModelFile binary(const std::string& data) { return read_model(data, "m.mdl", {}, {}); }

TEST(Models, BinaryFormatAndItsDamages) {
  const std::string box = binary_box();
  EXPECT_EQ(box.size(), 1340U);
  EXPECT_EQ(binary(box).mesh.triangles(0), 12U);
  // All cuts up to the box of the model; what follows it is optional.
  for (std::size_t n = 4; n < 1328; n += 3) EXPECT_THROW(binary(box.substr(0, n)), Error) << n;
  Random random(3);
  for (int i = 0; i < 10000; ++i) {
    std::string bad = box;
    for (int k = 0; k < 4; ++k) bad[4 + random.below(static_cast<std::uint32_t>(bad.size() - 4))] = static_cast<char>(random.below(256));
    try {
      binary(bad);
    } catch (const Error&) {
    }
  }
}

// `geometries` that all show the same `triangles`, made from one vertex buffer.
std::string binary_shared(std::uint32_t vertices, std::uint32_t triangles, std::uint32_t geometries) {
  std::string out = "UMDL";
  const auto u = [&](std::uint32_t v) { put(out, v); };
  u(1), u(vertices), u(1), u(0), u(0);
  for (std::uint32_t i = 0; i < vertices; ++i) {
    for (const std::uint32_t v : {i % 100, i / 100, i % 7}) put(out, static_cast<float>(v));
  }
  u(1), u(triangles * 3), u(4);
  for (std::uint32_t i = 0; i < triangles; ++i) u(i % (vertices - 2)), u(i % (vertices - 2) + 1), u(i % (vertices - 2) + 2);
  u(geometries);
  for (std::uint32_t i = 0; i < geometries; ++i) u(0), u(1), put(out, 0.0F), u(0), u(0), u(0), u(0), u(triangles * 3);
  u(0), u(0);
  for (int i = 0; i < 6; ++i) u(0);
  return out;
}

TEST(Models, SharedBuffersDoNotFillTheMemory) {
  const ModelFile shared = binary(binary_shared(5000, 100, 160));
  EXPECT_EQ(shared.mesh.vertices.size(), 5000U);
  EXPECT_EQ(shared.mesh.details[0].parts.size(), 160U);
  EXPECT_EQ(shared.mesh.triangles(0), 16000U);
  // 1.2 MB that stand for 190 MB of indices.
  try {
    binary(binary_shared(1000, 100000, 160));
    FAIL();
  } catch (const Error& error) {
    EXPECT_NE(std::string(error.what()).find("MB"), std::string::npos) << error.what();
  }
}

TEST(Models, BinaryAnimation) {
  std::string data("UANIwave\0", 9);
  put(data, 2.0F), put(data, std::uint32_t{1});
  data += std::string("arm\0\1", 5);
  put(data, std::uint32_t{2});
  for (const float v : {0.0F, 0.0F, 0.0F, 0.0F, 2.0F, 4.0F, 0.0F, 0.0F}) put(data, v);
  const auto all = read_animations(data, "a.ani", {});
  ASSERT_EQ(all.size(), 1U);
  EXPECT_EQ(all[0].tracks[0].positions[1].value.x, 4);
  for (std::size_t n = 4; n < data.size(); ++n) EXPECT_THROW(read_animations(data.substr(0, n), "a.ani", {}), Error);
}

TEST(Pictures, PngRoundTripAndDamages) {
  for (const PixelFormat format : {PixelFormat::grey8, PixelFormat::grey_alpha8, PixelFormat::rgb8, PixelFormat::rgba8, PixelFormat::grey16, PixelFormat::rgba16}) {
    Picture p(5, 3, format);
    for (std::size_t i = 0; i < p.bytes.size(); ++i) p.bytes[i] = static_cast<std::uint8_t>(i * 37);
    const Picture q = read_picture(write_png(p), "p.png");
    EXPECT_EQ(q.format, format);
    EXPECT_EQ(q.bytes, p.bytes);
  }
  Picture grey(2, 2, PixelFormat::grey8);
  grey.bytes = {10, 10, 10, 10};
  const Picture colour = to_rgba8(grey);
  EXPECT_EQ(colour.bytes[1], 10);
  EXPECT_EQ(with_levels(Picture(1, 5)).levels.size(), 3U);
  const std::string png = write_png(Picture(8, 8));
  for (std::size_t n = 0; n < png.size() - 12; n += 3) EXPECT_THROW(read_picture(png.substr(0, n), "p.png"), Error) << n;
  EXPECT_THROW(Picture(0, 1), Error);
  EXPECT_THROW(Picture(20000, 1), Error);
}

std::string dds(std::uint32_t width, std::uint32_t height, const char* code) {
  std::string out = "DDS ";
  for (const std::uint32_t v : {124U, 0x1007U, height, width, 0U, 0U, 0U}) put(out, v);
  out.append(44, '\0');
  put(out, std::uint32_t{32}), put(out, std::uint32_t{4});
  out += code;
  out.append(20, '\0');
  put(out, std::uint32_t{0x1000});
  out.append(16, '\0');
  return out;
}

TEST(Pictures, DdsBlocksAndSizes) {
  // One block of DXT1: both colours pure red, all pixels the first one.
  const std::string block("\x00\xF8\x00\xF8\x00\x00\x00\x00", 8);
  const Picture p = to_rgba8(read_picture(dds(4, 4, "DXT1") + block, "a.dds"));
  EXPECT_EQ(p.pixel(3, 3)[0], 255);
  EXPECT_EQ(p.pixel(3, 3)[1], 0);
  EXPECT_THROW(read_picture(dds(4, 4, "DXT1") + block.substr(0, 7), "a.dds"), Error);
  EXPECT_THROW(read_picture(dds(16000, 16000, "DXT1") + block, "a.dds"), Error);
  EXPECT_THROW(read_picture(dds(100000, 4, "DXT1") + block, "a.dds"), Error);
}

TEST(Files, NamesStayInsideAndWritingKeepsTheOldFile) {
  EXPECT_EQ(tidy_name("a/./b/../c "), "a/c ");
  EXPECT_THROW(tidy_name("a/../../b"), Error);
  EXPECT_THROW(tidy_name("/etc/passwd"), Error);
  EXPECT_THROW(read_file("."), FileError);
  EXPECT_THROW(write_file("no-such-folder/x", "y"), FileError);

  // A limit on the size of files stands for a full disk, also for a file of one byte.
  const std::string folder = testing::TempDir() + "lanthorn-full-" + std::to_string(::getpid());
  std::filesystem::create_directory(folder);
  write_file(folder + "/kept", "old");
  rlimit before{};
  ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &before), 0);
  const auto handler = std::signal(SIGXFSZ, SIG_IGN);
  const rlimit none{0, before.rlim_max};
  ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &none), 0);
  EXPECT_THROW(write_file(folder + "/kept", std::string(100000, 'x')), FileError);
  EXPECT_THROW(write_file(folder + "/new", "x"), FileError);
  setrlimit(RLIMIT_FSIZE, &before);
  std::signal(SIGXFSZ, handler);
  EXPECT_EQ(read_file(folder + "/kept"), "old");
  EXPECT_EQ(std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator()), 1);
  std::filesystem::remove_all(folder);
}

TEST(Shaders, IncludesAndMessages) {
  const ShaderSource source = [](const std::string& name) -> std::optional<std::string> {
    if (name == "a") return "#include \"b\"\nint a;\n";
    if (name == "b") return "#include \"a\"\nint b;\n";
    return std::nullopt;
  };
  const ShaderText text = expand_shader("a", source, {"X"});
  EXPECT_EQ(text.files, (std::vector<std::string>{"a", "b"}));
  EXPECT_EQ(name_shader_files("1:2(3): error", text.files), "b:2(3): error\n");
  EXPECT_THROW(expand_shader("c", source, {}), Error);
}

TEST(Options, RangesAndSurplus) {
  const app::Options o = app::parse_options({"render", "boxes", "-o", "a.png", "--size", "16x16384", "--camera", "1,2,3,4,5", "--threads", "auto"});
  EXPECT_EQ(o.size->second, 16384);
  EXPECT_EQ((*o.camera)[4], 5);
  const std::vector<std::vector<std::string>> bad = {{"--size", "15x16"},    {"--size", "20"},      {"--size", "20x20x"}, {"--fov", "nan"},       {"--fov", "171"},
                                                     {"--threads", "0"},     {"--threads", "65"},   {"--count", "-1"},    {"--count", "3 "},      {"--time", "inf"},
                                                     {"render"},             {"view", "a", "b"},    {"paint"},            {"--what"},             {"--seed"},
                                                     {"convert", "a"},       {"check"},             {"--shadows", "max"}, {"--camera", "1,2,3"},  {"view", "-o", "x"}};
  for (const auto& arguments : bad) EXPECT_THROW(app::parse_options(arguments), app::UsageError) << arguments[0] << arguments.back();
}

}  // namespace

TEST(SceneFile, NamesThatCannotBeReadAgainAreNotSaved) {
  for (const char* name : {"/tmp/a.png", "../a.png", ""}) {
    Scene scene;
    Material material;
    material.picture = std::string(name);
    scene.add_material("m", material);
    try {
      scene_to_json(scene);
      ADD_FAILURE() << "saved '" << name << "'";
    } catch (const Error& error) {
      EXPECT_NE(std::string(error.what()).find("material 'm'"), std::string::npos) << error.what();
    }
    Scene other;
    other.add_mesh("shape", std::make_shared<const Mesh>(make_shape({})), {}, FileSource{name, ""});
    EXPECT_THROW(scene_to_binary(other), Error) << name;
  }
}

TEST(SceneFile, PatternsThatCannotBeReadAgainAreRefusedAtOnce) {
  Scene scene;
  Material material;
  material.picture = Pattern{"marble", 64, 1};
  EXPECT_THROW(scene.add_material("m", material), Error);
  material.picture = Pattern{"checker", 0, 1};
  EXPECT_THROW(scene.add_material("m", material), Error);
  material.picture = std::monostate();
  material.normals = Pattern{"bricks", 5000, 1};
  EXPECT_THROW(scene.add_material("m", material), Error);
}
