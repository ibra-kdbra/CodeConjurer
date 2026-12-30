// Every example draws pictures without a display; the tests look at the parts that show whether the
// technique works. No picture is compared with a stored one, because drivers differ.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <set>

#include "kit/camera.h"
#include "magic_effects/lightning.h"
#include "start.h"

namespace glm {  // so that a failed test can print a colour
std::ostream& operator<<(std::ostream& out, const vec3& c) { return out << "(" << c.r << ", " << c.g << ", " << c.b << ")"; }
}  // namespace glm

namespace {

using glm::vec3;

// The pixels of a part of the picture. The limits are parts of width and height, y down. A test that looks beside the
// picture is wrong and fails.
struct Part {
  int left, top, right, bottom;
  Part(const kit::Image& image, float l, float t, float r, float b)
      : left(int(std::floor(l * float(image.width)))), top(int(std::floor(t * float(image.height)))),
        right(int(std::ceil(r * float(image.width)))), bottom(int(std::ceil(b * float(image.height)))) {
    if (left >= 0 && top >= 0 && right <= image.width && bottom <= image.height && left < right && top < bottom) return;
    ADD_FAILURE() << "no part of the picture: " << l << ", " << t << " to " << r << ", " << b;
    left = top = right = bottom = 0;
  }
};

// Mean colour from 0 to 1 of a part of the picture.
vec3 mean(const kit::Image& image, float left, float top, float right, float bottom) {
  const Part part(image, left, top, right, bottom);
  vec3 sum(0);
  int count = 0;
  for (int y = part.top; y < part.bottom; ++y)
    for (int x = part.left; x < part.right; ++x) {
      const uint8_t* p = image.at(x, y);
      sum += vec3(p[0], p[1], p[2]) / 255.0f;
      ++count;
    }
  return sum / float(std::max(count, 1));
}
vec3 mean(const kit::Image& image) { return mean(image, 0, 0, 1, 1); }
vec3 around(const kit::Image& image, float x, float y, float r = 0.012f) { return mean(image, x - r, y - r, x + r, y + r); }
float light(const vec3& colour) { return glm::dot(colour, vec3(0.30f, 0.59f, 0.11f)); }

// Mean difference of two pictures, from 0 to 1.
float difference(const kit::Image& a, const kit::Image& b) {
  if (a.rgba.size() != b.rgba.size()) return 1;
  double sum = 0;
  for (size_t i = 0; i < a.rgba.size(); ++i) sum += std::abs(a.rgba[i] - b.rgba[i]);
  return float(sum / 255 / 0.75 / double(a.rgba.size()));  // the fourth value is always 255
}

// Mean difference between neighbouring pixels: large for a picture with much detail.
float detail(const kit::Image& image, float left, float top, float right, float bottom) {
  const Part part(image, left, top, right, bottom);
  double sum = 0;
  int count = 0;
  for (int y = part.top; y < part.bottom - 1; ++y)
    for (int x = part.left; x < part.right - 1; ++x) {
      sum += std::abs(image.at(x, y)[1] - image.at(x + 1, y)[1]) + std::abs(image.at(x, y)[1] - image.at(x, y + 1)[1]);
      count += 2;
    }
  return float(sum / 255 / std::max(count, 1));
}

// Mean square of these differences. A blurred edge has the same sum of differences as a sharp one, but a
// smaller sum of squares.
float sharpness(const kit::Image& image, float left = 0, float top = 0, float right = 1, float bottom = 1) {
  const Part part(image, left, top, right, bottom);
  double sum = 0;
  int count = 0;
  for (int y = part.top; y < part.bottom - 1; ++y)
    for (int x = part.left; x < part.right - 1; ++x, ++count) {
      const int here = image.at(x, y)[1], a = here - image.at(x + 1, y)[1], b = here - image.at(x, y + 1)[1];
      sum += a * a + b * b;
    }
  return float(sum / 65025 / std::max(count, 1));
}

size_t colours(const kit::Image& image) {
  std::set<uint32_t> all;
  for (size_t i = 0; i < image.rgba.size(); i += 4)
    all.insert(uint32_t(image.rgba[i]) << 16 | uint32_t(image.rgba[i + 1]) << 8 | image.rgba[i + 2]);
  return all.size();
}

bool noOpenGL = false;

struct Pictures : testing::Test {
  void SetUp() override {
    if (noOpenGL) GTEST_SKIP() << "no OpenGL without a display on this computer";
  }
};

// Draws a picture and reads it back. Any word of the program or of the driver is a failure.
kit::Image render(const std::string& name, std::vector<std::string> arguments = {}, const Where& where = {}) {
  static int number = 0;
  const std::string file = scratch() / (name + std::to_string(++number) + ".png");
  arguments.insert(arguments.begin(), {"--render", file, "--debug"});
  if (std::none_of(arguments.begin(), arguments.end(), [](const std::string& a) { return a == "--size"; }))
    arguments.insert(arguments.end(), {"--size", "320x180"});
  std::string line = name;
  for (const std::string& argument : arguments) line += " " + argument;
  const Finished result = start(programOf(name), arguments, where);
  EXPECT_EQ(result.status, 0) << line;
  EXPECT_EQ(result.out + result.err, "") << line;
  if (result.status != 0) return kit::Image(320, 180);
  kit::Image image = kit::readImage(file);
  std::filesystem::remove(file);
  return image;
}

// ---------------------------------------------------------------- all examples

struct EveryExample : Pictures, testing::WithParamInterface<std::string> {};

TEST_P(EveryExample, EveryKeyChangesThePicture) {
  const std::string name = GetParam();
  const kit::Image plain = render(name, {});
  EXPECT_EQ(plain.width, 320);
  EXPECT_EQ(plain.height, 180);
  EXPECT_GT(colours(plain), 3u);
  std::map<std::vector<uint8_t>, std::string> seen{{plain.rgba, "the start"}};
  for (const KeyLine& key : ownKeys(name)) {
    const kit::Image image = render(name, {"--mode", key.key});
    // The spells begin at time 0 anyway.
    const bool same = key.atStart || (name == "magic_effects" && key.key == "R");
    if (same) {
      EXPECT_EQ(image.rgba, plain.rgba) << "key " << key.key;
      continue;
    }
    const auto [other, isNew] = seen.emplace(image.rgba, "key " + key.key);
    EXPECT_TRUE(isNew) << "key " << key.key << " (" << key.label << ") shows the same as " << other->second;
  }
}

TEST_P(EveryExample, SamePictureEverywhere) {
  const std::string name = GetParam();
  const kit::Image one = render(name, {"--seed", "5"});
  const std::filesystem::path other = scratch() / "a b \xc3\xbc";
  std::filesystem::create_directories(other);
  EXPECT_EQ(one.rgba, render(name, {"--seed", "5"}, {other}).rgba);
}

TEST_P(EveryExample, AnySizeAndNumberOfSamples) {
  const std::string name = GetParam();
  for (const auto& [width, height] : {std::pair{64, 64}, {200, 600}, {1920, 1080}, {17, 16}}) {
    const std::string size = std::to_string(width) + "x" + std::to_string(height);
    const kit::Image image = render(name, {"--size", size});
    EXPECT_EQ(image.width, width);
    EXPECT_EQ(image.height, height);
    EXPECT_GT(colours(image), 3u) << size;
  }
  EXPECT_LT(difference(render(name, {"--samples", "0"}), render(name, {})), 0.05f);
}

TEST_P(EveryExample, LooksIntoAllDirections) {
  // Inside things, below the ground, straight up and down: nothing may fail there.
  for (const std::string view : {"0,0.5,0,0,0.5,-1", "0,2,0,0,9,0", "3,40,3,3,0,3", "-30,-5,8,0,0,0", "0,10.4,0,5,10.4,1"})
    render(GetParam(), {"--camera", view, "--size", "96x54"});
}

// ---------------------------------------------------------------- one example each

// The same camera as in the program, to find a place of the scene in the picture.
struct Look {
  kit::View view;
  float fieldOfView = 50, aspect = 16.0f / 9;

  std::string text() const {
    std::ostringstream out;
    out << view.eye.x << ',' << view.eye.y << ',' << view.eye.z << ',' << view.target.x << ',' << view.target.y << ',' << view.target.z;
    return out.str();
  }
  glm::vec2 at(const vec3& place) const {
    kit::Camera camera;
    camera.fieldOfView = fieldOfView;
    camera.look(view);
    const glm::vec4 clip = camera.clipFromView(aspect) * camera.viewFromWorld() * glm::vec4(place, 1);
    return {0.5f + 0.5f * clip.x / clip.w, 0.5f - 0.5f * clip.y / clip.w};
  }
  vec3 colour(const kit::Image& image, const vec3& place, float r = 0.008f) const {
    const glm::vec2 p = at(place);
    return around(image, p.x, p.y, r);
  }
};

kit::Image render(const std::string& name, const Look& look, std::vector<std::string> arguments = {}) {
  arguments.insert(arguments.end(), {"--camera", look.text()});
  return render(name, std::move(arguments));
}

bool near(const vec3& a, const vec3& b, float limit = 0.02f) { return glm::all(glm::lessThan(glm::abs(a - b), vec3(limit))); }

// Every test suite below has the name of its example, so that ctest can run them example by example.
#define EXAMPLE(name) \
  struct name : Pictures {}

EXAMPLE(triangle);
TEST_F(triangle, ColoursBlendAndProportionsStay) {
  const kit::Image wide = render("triangle", {"--size", "480x160"}), square = render("triangle", {"--size", "160x160"});
  EXPECT_TRUE(near(around(square, 0.5f, 0.5f, 0.01f), vec3(1 / 3.0f), 0.03f)) << around(square, 0.5f, 0.5f, 0.01f);
  const Look look{{{0, 0, 2.4f}, vec3(0)}, 50, 1};
  const vec3 corners[] = {{0, 0.75f, 0}, {-0.65f, -0.375f, 0}, {0.65f, -0.375f, 0}};
  for (int i = 0; i < 3; ++i) EXPECT_GT(look.colour(square, corners[i], 0.005f)[i], 0.85f) << i;
  // The wide picture only has more background at both sides.
  double sum = 0;
  for (int y = 0; y < 160; ++y)
    for (int x = 0; x < 160; ++x) sum += std::abs(wide.at(x + 160, y)[0] - square.at(x, y)[0]);
  EXPECT_LT(sum / 160 / 160, 1);
}

EXAMPLE(rotating_cube);
TEST_F(rotating_cube, SixColoursAndOneTurnInTwelveSeconds) {
  const vec3 paints[] = {{0.90f, 0.33f, 0.24f}, {0.98f, 0.77f, 0.18f}, {0.28f, 0.65f, 0.42f},
                         {0.16f, 0.45f, 0.72f}, {0.55f, 0.32f, 0.64f}, {0.95f, 0.95f, 0.92f}};
  std::set<int> seen;
  for (const char* view : {"0,3.2,6,0,0.9,0", "0,-3,5,0,1.7,0"})
    for (const char* time : {"0", "3", "6", "9"}) {
      const kit::Image image = render("rotating_cube", {"--time", time, "--camera", view, "--samples", "0"});
      for (int i = 0; i < 6; ++i)
        for (size_t p = 0; p < image.rgba.size(); p += 4)
          if (near(vec3(image.rgba[p], image.rgba[p + 1], image.rgba[p + 2]) / 255.0f, paints[i], 0.004f)) seen.insert(i);
    }
  EXPECT_EQ(seen.size(), 6u);
  const kit::Image start = render("rotating_cube", {"--time", "0"});
  EXPECT_LT(difference(start, render("rotating_cube", {"--time", "12"})), 0.002f);
  EXPECT_GT(difference(start, render("rotating_cube", {"--time", "4"})), 0.01f);
}

EXAMPLE(mouse_control);
TEST_F(mouse_control, EverySideLooksDifferent) {
  auto middle = [](const char* view) { return around(render("mouse_control", {"--camera", view}), 0.5f, 0.5f); };
  const vec3 right = middle("7,0.8,0,0,0.8,0"), front = middle("0,0.8,7,0,0.8,0"), top = middle("0,8,0.1,0,0.8,0"), left = middle("-7,0.8,0,0,0.8,0");
  EXPECT_GT(right.r, 1.5f * right.g) << right;
  EXPECT_GT(front.b, 1.5f * front.r) << front;
  EXPECT_GT(top.g, 1.2f * top.r) << top;
  EXPECT_GT(left.b, 1.2f * left.g) << left;
  EXPECT_GT(left.r, 1.2f * left.g) << left;
}

EXAMPLE(texture_plane);
struct Painted {
  std::string file;
  vec3 colour[4];  // upper left, upper right, lower left, lower right quarter as seen by a reader
};
Painted showImage(const kit::Image& image, const char* ending = ".png") {
  Painted result;
  result.file = scratch() / (std::string("shown") + ending);
  kit::writeImage(image, result.file);
  const Look look{{{0, 5.2f, 2.2f}, {0, 0, 0.1f}}};
  const kit::Image picture = render("texture_plane", look, {"--image", result.file, "--time", "0"});
  // The longer side of the picture is 4 units long.
  const glm::vec2 quarter = glm::vec2(image.width, image.height) / float(std::max(image.width, image.height));
  for (int i = 0; i < 4; ++i)
    result.colour[i] = look.colour(picture, {i % 2 ? quarter.x : -quarter.x, 0, i / 2 ? quarter.y : -quarter.y}, 0.002f);
  return result;
}
TEST_F(texture_plane, PictureIsNotMirrored) {
  for (const auto& [width, height] : {std::pair{64, 64}, {31, 17}, {18, 95}}) {
    kit::Image image(width, height);
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        uint8_t* p = image.at(x, y);
        p[0] = x < width / 2 ? 255 : 0;   // red on the left
        p[1] = y < height / 2 ? 255 : 0;  // green at the top
        p[2] = 40;
        p[3] = 255;
      }
    for (const char* ending : {".png", ".ppm"}) {
      const Painted shown = showImage(image, ending);
      for (int i = 0; i < 4; ++i) {
        EXPECT_NEAR(shown.colour[i].r, i % 2 == 0, 0.02f) << width << "x" << height << " " << i;
        EXPECT_NEAR(shown.colour[i].g, i < 2, 0.02f) << width << "x" << height << " " << i;
      }
    }
  }
}
TEST_F(texture_plane, OnePixelAndTransparency) {
  kit::Image one(1, 1);
  one.rgba = {200, 100, 50, 255};
  EXPECT_TRUE(near(showImage(one).colour[0], vec3(200, 100, 50) / 255.0f));
  one.rgba = {200, 100, 50, 0};
  EXPECT_TRUE(near(showImage(one).colour[0], vec3(0.16f, 0.20f, 0.24f)));  // the background
  one.rgba = {255, 255, 255, 128};
  EXPECT_TRUE(near(showImage(one).colour[0], (vec3(0.16f, 0.20f, 0.24f) + vec3(1)) * 0.5f));
}
TEST_F(texture_plane, BrokenPictures) {
  const std::string broken = scratch() / "broken.png", program = programOf("texture_plane");
  std::ofstream(broken) << "\x89PNG\r\n\x1a\nnothing";
  for (const std::string& file : {broken, std::string("/none/none.png"), scratch().string()}) {
    const Finished result = start(program, {"--render", scratch() / "x.png", "--image", file});
    EXPECT_EQ(result.status, 1);
    EXPECT_NE(result.err.find(file), std::string::npos) << result.err;
  }
  EXPECT_EQ(start(program, {"--image", ""}).status, 2);
  EXPECT_FALSE(std::filesystem::exists(scratch() / "x.png"));
}

EXAMPLE(sphere_light);
TEST_F(sphere_light, FacetsCornersPixels) {
  std::vector<size_t> count;
  std::vector<float> peak;
  for (const char* mode : {"0", "1", "2"}) {
    const kit::Image image = render("sphere_light", {"--mode", mode, "--samples", "0", "--camera", "0,1.1,4,0,1.1,0", "--size", "160x160"});
    // Only the ball: a circle in the middle.
    std::set<uint32_t> colours;
    int brightest = 0;
    for (int y = 50; y < 110; ++y)
      for (int x = 50; x < 110; ++x) {
        const uint8_t* p = image.at(x, y);
        colours.insert(uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]);
        brightest = std::max(brightest, int(p[2]));
      }
    count.push_back(colours.size());
    peak.push_back(float(brightest));
  }
  EXPECT_LT(count[0], 250u);  // one for each triangle that is visible
  EXPECT_GT(count[2], 3 * count[0]);
  EXPECT_GT(peak[2], peak[1]);  // the highlight between the corners is lost in mode 1
}
TEST_F(sphere_light, LampReachesEverySide) {
  const Look look{{{0, 7, 0.1f}, {0, 1.1f, 0}}};
  vec3 sides[] = {{0.6f, 1.7f, 0}, {-0.6f, 1.7f, 0}, {0, 1.7f, 0.6f}, {0, 1.7f, -0.6f}};
  float least[4] = {9, 9, 9, 9}, most[4] = {};
  for (const char* time : {"0", "1.75", "3.5", "5.25"}) {
    const kit::Image image = render("sphere_light", look, {"--time", time, "--mode", "A"});
    for (int i = 0; i < 4; ++i) {
      const float seen = light(look.colour(image, sides[i]));
      least[i] = std::min(least[i], seen);
      most[i] = std::max(most[i], seen);
    }
  }
  for (int i = 0; i < 4; ++i) EXPECT_GT(most[i], 1.3f * least[i]) << i;
}
TEST_F(sphere_light, SpotAndHighlight) {
  const Look look{{{0, 9, 0.1f}, vec3(0)}};
  const kit::Image all = render("sphere_light", look), spot = render("sphere_light", look, {"--mode", "W"});
  const vec3 far(3.4f, 0, -3.4f);
  EXPECT_LT(light(look.colour(spot, far)), 0.9f * light(look.colour(all, far)));
  const vec3 near_(2.3f, 0, 2.3f);  // on the ground at the side of the lamp, outside the spot
  EXPECT_LT(light(look.colour(spot, near_)), 0.6f * light(look.colour(all, near_)));
  // The side of the ball below the lamp has the same light.
  const vec3 lit = vec3(0, 1.1f, 0) + 0.95f * glm::normalize(vec3(2.1f * std::sin(1.32f), 1.5f, 2.1f * std::cos(1.32f)));
  EXPECT_NEAR(light(look.colour(spot, lit)), light(look.colour(all, lit)), 0.05f);
  EXPECT_GT(light(mean(render("sphere_light"))), light(mean(render("sphere_light", {"--mode", "A"}))));
}

EXAMPLE(terrain_camera);
TEST_F(terrain_camera, WalkingFindsTheGround) {
  // Wherever the camera is put, walking brings it above the ground of the same place.
  const kit::Image high = render("terrain_camera", {"--mode", "N", "--camera", "20,90,30,40,90,10"});
  EXPECT_LT(difference(high, render("terrain_camera", {"--mode", "N", "--camera", "20,-50,30,40,-50,10"})), 1e-4f);
  // The wall at the border: from far outside the camera comes to its nearest place inside.
  EXPECT_LT(difference(render("terrain_camera", {"--mode", "N", "--camera", "9000,0,0,8000,0,0"}),
                       render("terrain_camera", {"--mode", "N", "--camera", "5000,0,0,4000,0,0"})), 1e-4f);
}

EXAMPLE(bumpmapping);
TEST_F(bumpmapping, SlopesTowardsTheLampAreBrighter) {
  // Seen from above: x to the right, z down. The lamp stands at (2.2 cos a, 1.1, 2.2 sin a), a = 0.8 t.
  const Look look{{{0, 6, 0.01f}, {0, 0, 0}}, 50, 1};
  for (const std::string relief : {"1", "2"}) {
    const kit::Image heights = render("bumpmapping", look, {"--size", "240x240", "--mode", relief + "H"});
    for (const float time : {0.0f, 1.0f, 2.5f, 4.0f, 5.5f, 7.0f}) {
      const std::string moment = std::to_string(time);
      const kit::Image lit = render("bumpmapping", look, {"--size", "240x240", "--mode", relief, "--time", moment});
      const kit::Image flat = render("bumpmapping", look, {"--size", "240x240", "--mode", relief + "F", "--time", moment});
      const glm::vec2 lamp = 2.2f * glm::vec2(std::cos(0.8f * time), std::sin(0.8f * time));
      double product = 0, a = 0, b = 0;
      for (int y = 40; y < 200; ++y)
        for (int x = 40; x < 200; ++x) {
          const glm::vec2 slope(heights.at(x + 1, y)[1] - heights.at(x - 1, y)[1], heights.at(x, y + 1)[1] - heights.at(x, y - 1)[1]);
          const glm::vec2 place = (glm::vec2(x, y) - 119.5f) / 240.0f * 5.6f;  // width of the view on the ground
          const double facing = -glm::dot(slope, glm::normalize(lamp - place));
          const double more = lit.at(x, y)[1] - flat.at(x, y)[1];
          product += facing * more;
          a += facing * facing;
          b += more * more;
        }
      EXPECT_GT(product / std::sqrt(a * b), 0.45) << "relief " << relief << ", " << time << " seconds";
    }
  }
}

EXAMPLE(framebuffer);
TEST_F(framebuffer, Effects) {
  std::vector<kit::Image> image;
  for (const char* mode : {"0", "1", "2", "3", "4", "5"}) image.push_back(render("framebuffer", {"--mode", mode}));
  for (int i = 0; i < 20; ++i) {
    const float x = 0.05f + 0.045f * float(i), y = 0.2f + 0.03f * float(i);
    EXPECT_TRUE(near(around(image[1], x, y, 0.001f), vec3(1) - around(image[0], x, y, 0.001f), 0.01f));
  }
  float before = sharpness(image[0]);
  for (int blur = 2; blur <= 4; ++blur) {
    const float now = sharpness(image[size_t(blur)]);
    EXPECT_LT(now, 0.6f * before) << blur;
    before = now;
    // No shift, no dark border: large parts and the edges keep their mean colour.
    EXPECT_TRUE(near(mean(image[size_t(blur)]), mean(image[0]), 0.02f));
    EXPECT_TRUE(near(mean(image[size_t(blur)], 0, 0, 1, 0.03f), mean(image[0], 0, 0, 1, 0.1f), 0.04f));
    EXPECT_TRUE(near(mean(image[size_t(blur)], 0, 0, 0.02f, 1), mean(image[0], 0, 0, 0.06f, 1), 0.04f));
  }
  EXPECT_LT(light(around(image[5], 0.03f, 0.05f)), 0.05f);  // no edge in the sky
  EXPECT_GT(detail(image[5], 0, 0, 1, 1), 0.01f);
}

EXAMPLE(lod_terrain);
TEST_F(lod_terrain, NoHoles) {
  // Straight down there is nothing but ground; a hole would show the bright colour of the haze.
  for (const char* view : {"0,150,0,0,0,0.1", "200,160,-170,200,0,-170.1", "-300,140,250,-300,0,250.1"}) {
    const kit::Image image = render("lod_terrain", {"--camera", view, "--samples", "0"});
    int holes = 0;
    for (int y = 1; y < image.height - 1; ++y)
      for (int x = 1; x < image.width - 1; ++x) {
        const int here = image.at(x, y)[2];
        // A single bright pixel among darker ones.
        holes += here > image.at(x - 1, y)[2] + 60 && here > image.at(x + 1, y)[2] + 60;
      }
    EXPECT_EQ(holes, 0) << view;
  }
  EXPECT_LT(difference(render("lod_terrain", {"--mode", "N", "--camera", "20,90,30,40,90,10"}),
                       render("lod_terrain", {"--mode", "N", "--camera", "20,-50,30,40,-50,10"})), 1e-4f);
}

EXAMPLE(shadow_mapping);
TEST_F(shadow_mapping, ShadowsWhereTheyBelong) {
  // Light 1 comes from (-0.75, 0.85, 0.35); a column stands at (0, 0, 7.5).
  const Look look{{{2, 11, 9.5f}, {2, 0, 6.7f}}};
  const kit::Image lit = render("shadow_mapping", look, {"--mode", "E"});
  const vec3 shadow(0.75f / 0.85f * 2, 0, 7.5f - 0.35f / 0.85f * 2), sunny(4.5f, 0, 8.5f);
  for (const std::string mode : {"R", "T", "Y", "U", "F", "G"}) {
    const kit::Image image = render("shadow_mapping", look, {"--mode", mode});
    EXPECT_LT(light(look.colour(image, shadow)), 0.7f * light(look.colour(lit, shadow))) << mode;
    // No stripes on ground that the sun reaches.
    EXPECT_TRUE(near(look.colour(image, sunny, 0.03f), look.colour(lit, sunny, 0.03f), 0.004f)) << mode;
  }
  // The shadow begins at the foot of the block below the column, which is 1.3 wide and 0.3 high.
  const Look close{{{1.6f, 1.2f, 7.4f}, {0.68f, 0, 7.4f}}};
  const vec3 foot(0.65f + 0.05f, 0, 7.45f);
  EXPECT_LT(light(close.colour(render("shadow_mapping", close, {"--mode", "UH"}), foot, 0.004f)),
            0.75f * light(close.colour(render("shadow_mapping", close, {"--mode", "E"}), foot, 0.004f)));
  // Outside the map everything is lit.
  const Look outside{{{30, 6, 0}, {33, 0, 0}}};
  EXPECT_LT(difference(render("shadow_mapping", outside), render("shadow_mapping", outside, {"--mode", "E"})), 1e-3f);
}

EXAMPLE(ambient_occlusion);
TEST_F(ambient_occlusion, GapsAreDarkOpenSurfacesAreNot) {
  // Where the block at (4, 0, 4) meets the ground, and on the ground far from all blocks.
  const Look look{{{6.2f, 7.4f, 8.6f}, {4, 0, 3}}};
  const kit::Image alone = render("ambient_occlusion", look, {"--mode", "UO"});
  EXPECT_LT(light(look.colour(alone, {4, 0, 4.85f}, 0.004f)), 0.8f);
  EXPECT_GT(light(look.colour(alone, {8, 0, 0}, 0.004f)), 0.97f);
  const Look open{{{12, 5, 12}, {12, 0, 9}}};
  EXPECT_GT(light(open.colour(render("ambient_occlusion", open, {"--mode", "UO"}), {12, 0, 10}, 0.05f)), 0.97f);
}
TEST_F(ambient_occlusion, NoBordersInFrontOfTheSky) {
  // From below the horizon line of the blocks: pixels of the sky keep their colour in every mode.
  const std::string view = "11,0.8,13,0,2.2,0";
  const kit::Image off = render("ambient_occlusion", {"--mode", "E", "--camera", view, "--samples", "0"});
  for (const char* mode : {"R", "T", "Y", "U"}) {
    const kit::Image image = render("ambient_occlusion", {"--mode", mode, "--camera", view, "--samples", "0"});
    int sky = 0;
    for (int y = 0; y < 180; ++y)
      for (int x = 0; x < 320; ++x) {
        const uint8_t *a = off.at(x, y), *b = image.at(x, y);
        if (a[0] != off.at(0, 0)[0] || a[2] != off.at(0, 0)[2]) continue;
        ++sky;
        ASSERT_NEAR(a[1], b[1], 1) << mode << " " << x << " " << y;
      }
    EXPECT_GT(sky, 5000);
  }
}

EXAMPLE(grass);
TEST_F(grass, BothWaysShowTheSameMeadow) {
  EXPECT_LT(difference(render("grass", {"--mode", "1"}), render("grass", {"--mode", "2"})), 0.002f);
}
TEST_F(grass, NumberOfBlades) {
  // More blades cover more of the dark ground.
  const std::string view = "0,14,0.1,0,0,0";
  const float one = light(mean(render("grass", {"--blades", "1", "--camera", view}))),
              some = light(mean(render("grass", {"--blades", "20000", "--camera", view}))),
              many = light(mean(render("grass", {"--blades", "300000", "--camera", view})));
  EXPECT_GT(some, one + 0.005f);
  EXPECT_GT(many, some + 0.005f);
}

EXAMPLE(water);
TEST_F(water, LightMakesItBrighter) {
  for (const std::string sun : {"V", "B", "N", "M"})
    EXPECT_GT(light(mean(render("water", {"--mode", sun}))), 1.15f * light(mean(render("water", {"--mode", sun + "O"})))) << sun;
}
TEST_F(water, MirrorPictureLiesUnderTheThing) {
  // Posts stand behind the pool. In the bright mirror picture of the sky each of them is a darker line,
  // as far below the surface as the post is above it, and bent a little by the waves.
  const Look look{{{0, 1.0f, 4.5f}, {0, 0, -5.7f}}};
  const kit::Image image = render("water", look, {"--time", "0"});
  for (const float post : {-3.2f, 0.0f, 6.4f})
    for (const float height : {1.0f, 1.6f}) {
      const glm::vec2 below = look.at({post, -height, -5.7f});
      float darkest = 1;
      for (float dx = -0.03f; dx <= 0.03f; dx += 0.005f) darkest = std::min(darkest, light(around(image, below.x + dx, below.y, 0.003f)));
      const float beside = light(mean(image, below.x - 0.07f, below.y - 0.01f, below.x - 0.05f, below.y + 0.01f));
      EXPECT_LT(darkest, beside - 0.03f) << post << " " << height;
    }
}
TEST_F(water, DeepPartsAreLessClear) {
  // The tiles are light and dark; under more water the difference gets smaller.
  float contrast[4] = {};
  for (int step = 0; step < 4; ++step) {
    const float x = -6 + 4 * float(step);
    const Look look{{{x, 5, 0.1f}, {x, 0, 0}}};
    const kit::Image image = render("water", look, {"--mode", "YO"});
    const float depth = -0.6f - 1.1f * float(step);
    float sums[2] = {};
    for (int tile = 0; tile < 4; ++tile) {
      const vec3 place(x + (tile % 2 ? 1.0f : -1.0f), depth * 0.75f, tile / 2 ? 2.0f : 0.0f);
      sums[(tile + tile / 2) % 2] += light(look.colour(image, place, 0.03f));
    }
    contrast[step] = std::abs(sums[0] - sums[1]) / (sums[0] + sums[1]);
  }
  EXPECT_GT(contrast[0], 1.5f * contrast[2]) << contrast[0];
  EXPECT_GT(contrast[1], 1.2f * contrast[3]) << contrast[1];
}
TEST_F(water, SeenFromBelow) {
  const kit::Image image = render("water", {"--camera", "4,-1.4,2,-6,-0.4,-1"});
  EXPECT_GT(light(mean(image)), 0.1f);
  EXPECT_GT(detail(image, 0, 0, 1, 1), 0.002f);
}

EXAMPLE(sky);
TEST_F(sky, ColoursOfTheDay) {
  // Away from the sun, half way up.
  auto top = [](const char* key) { return mean(render("sky", {"--mode", std::string(key) + "Y", "--camera", "0,3,0,5,6,8"}), 0, 0, 1, 0.3f); };
  const vec3 noon = top("V"), night = top("M");
  EXPECT_GT(noon.b, 1.4f * noon.r) << noon;
  EXPECT_LT(light(night), 0.3f * light(noon)) << night;
  EXPECT_GT(night.b, night.r) << night;
  // Towards the sun at sunset: (cos, sin, ...) of the place 0.497 of the day, close to the horizon.
  const kit::Image evening = render("sky", {"--mode", "NY", "--camera", "0,3,0,-6.2,3.3,-6.2"});
  const vec3 horizon = mean(evening, 0.3f, 0.3f, 0.7f, 0.5f);
  EXPECT_GT(horizon.r, 1.25f * horizon.b) << horizon;
}
TEST_F(sky, SunStandsWhereTheLightComesFrom) {
  for (const auto& [key, day] : {std::pair{"V", 0.25f}, {"B", 0.40f}}) {
    const float around_ = day * 6.2831853f;
    const vec3 way(std::cos(around_) * 0.62f, std::sin(around_) * 0.85f, -0.62f);
    const Look look{{{0, 3, 0}, vec3(0, 3, 0) + way * 10.0f}};
    const kit::Image image = render("sky", look, {"--mode", std::string(key) + "Y"});
    EXPECT_GT(light(around(image, 0.5f, 0.5f, 0.004f)), 0.97f) << key;
    EXPECT_LT(light(mean(image, 0, 0, 0.1f, 0.1f)), 0.9f) << key;
  }
}
TEST_F(sky, NoSuddenChanges) {
  // The quickest hours are those around sunset and sunrise.
  for (const int first : {22, 51}) {
    kit::Image before = render("sky", {"--time", std::to_string(first), "--size", "64x36"});
    for (int half = 1; half <= 18; ++half) {
      const kit::Image now = render("sky", {"--time", std::to_string(float(first) + 0.5f * float(half)), "--size", "64x36"});
      EXPECT_LT(difference(before, now), 0.075f) << first << " " << half;
      before = now;
    }
  }
}

EXAMPLE(particles);
TEST_F(particles, FireAndSnow) {
  const Look look{{{0, 1.6f, 7}, {0, 1.6f, 0}}};
  const kit::Image none = render("particles", look, {"--particles", "0"}), some = render("particles", look),
                   many = render("particles", look, {"--particles", "100000"});
  const vec3 low = look.colour(some, {0, 0.5f, 0}, 0.02f), high = look.colour(some, {0, 1.6f, 0}, 0.01f);
  EXPECT_GT(light(low), 0.6f) << low;
  EXPECT_LT(light(high), 0.7f * light(low)) << high;
  EXPECT_GT(high.r, 1.5f * high.b) << high;
  EXPECT_LT(light(look.colour(none, {0, 0.9f, 0}, 0.01f)), 0.5f * light(look.colour(some, {0, 0.9f, 0}, 0.01f)));
  // Ten times the number of flames, but not ten times the light.
  EXPECT_NEAR(light(look.colour(many, {0, 0.7f, 0}, 0.02f)), light(look.colour(some, {0, 0.7f, 0}, 0.02f)), 0.25f);
  EXPECT_GT(detail(some, 0, 0, 1, 0.4f), 2 * detail(none, 0, 0, 1, 0.4f)) << "no snow";
  EXPECT_EQ(start(programOf("particles"), {"--particles", "100001"}).status, 2);
}

EXAMPLE(tree);
TEST_F(tree, NextTreeIsTheOneOfTheNextSeed) {
  EXPECT_EQ(render("tree", {"--mode", "R"}).rgba, render("tree", {"--seed", "2"}).rgba);
  EXPECT_EQ(render("tree", {"--mode", "RRR"}).rgba, render("tree", {"--seed", "4"}).rgba);
  EXPECT_GT(difference(render("tree"), render("tree", {"--seed", "2"})), 0.01f);
  EXPECT_GT(difference(render("tree", {"--time", "1"}), render("tree", {"--time", "1.5"})), 1e-4f) << "no wind";
}

EXAMPLE(atmospheric_scattering);
TEST_F(atmospheric_scattering, DayAndNightFromEverySide) {
  int days = 0, nights = 0;
  for (int moment = 0; moment < 4; ++moment)
    for (int side = 0; side < 4; ++side) {
      const float angle = 0.9f + float(moment) * 1.5707963f, from = 0.4f + float(side) * 1.5707963f;
      const vec3 toSun = glm::normalize(vec3(std::sin(angle), 0.12f, std::cos(angle)));
      const vec3 toEye = glm::normalize(vec3(std::sin(from), 0.2f, std::cos(from)));
      const Look look{{toEye * 26.0f, vec3(0)}};
      const kit::Image image = render("atmospheric_scattering", look, {"--time", std::to_string(moment * 10)});
      const vec3 day = glm::normalize(toEye + 0.7f * toSun), night = glm::normalize(toEye - 0.7f * toSun);
      if (glm::dot(day, toSun) > 0.45f) {
        ++days;
        EXPECT_GT(light(look.colour(image, day * 10.0f, 0.02f)), 0.25f) << moment << " " << side;
      }
      if (glm::dot(night, toSun) < -0.35f) {
        ++nights;
        EXPECT_LT(light(look.colour(image, night * 10.0f, 0.02f)), 0.05f) << moment << " " << side;
      }
    }
  EXPECT_GE(days, 8);
  EXPECT_GE(nights, 8);
}
TEST_F(atmospheric_scattering, EdgeIsBlueAndTheSunShinesThroughTheAir) {
  // The sun is at the right of the eye: a thin blue line along the lit edge.
  const vec3 toSun = glm::normalize(vec3(std::sin(0.9f), 0.12f, std::cos(0.9f)));
  const vec3 beside = glm::normalize(glm::cross(vec3(0, 1, 0), toSun)), up = glm::cross(toSun, beside);
  const Look look{{-beside * 26.0f, vec3(0)}};
  const kit::Image side = render("atmospheric_scattering", look, {"--time", "0", "--size", "640x360"});
  // The edge as the eye sees it lies a little in front of the middle.
  const vec3 edge = (toSun * std::cos(0.39f) - beside * std::sin(0.39f)) * 10.12f;
  const vec3 blue = look.colour(side, edge, 0.004f);
  EXPECT_GT(blue.b, 1.15f * blue.r) << blue;
  EXPECT_LT(light(look.colour(side, edge * 1.12f, 0.004f)), 0.06f) << "the air ends";
  // The sun behind the edge: orange light in the air, darkness on the planet.
  const Look behind{{-toSun * 26.0f, vec3(0)}};
  const kit::Image dark = render("atmospheric_scattering", behind, {"--time", "0", "--size", "640x360"});
  const vec3 glow = behind.colour(dark, (up * std::cos(0.39f) - toSun * std::sin(0.39f)) * 10.06f, 0.003f);
  EXPECT_GT(glow.r, 1.2f * glow.b) << glow;
  EXPECT_LT(light(around(dark, 0.5f, 0.5f)), 0.01f);
}
TEST_F(atmospheric_scattering, NoInvalidNumbers) {
  // Inside the air by day there is light in every direction. A wrong number would be a black pixel.
  for (const std::string view : {"8.1,1.3,6.1,20,8,-10", "8.1,1.3,6.1,8,30,6", "8.4,1.4,6.4,0,0,0", "8,2,6,-9,4,30"}) {
    const kit::Image image = render("atmospheric_scattering", {"--time", "0", "--camera", view});
    for (size_t i = 0; i < image.rgba.size(); i += 4) ASSERT_GT(image.rgba[i + 2], 0) << view;
  }
}

EXAMPLE(volumetric_clouds);
TEST_F(volumetric_clouds, AmountGoesFromNoneToFull) {
  const Look up{{{5, 36, 5}, {15, 90, -15}}, 58};  // above the towers
  const kit::Image none = render("volumetric_clouds", up, {"--mode", "NNNNNNN"});
  EXPECT_LT(detail(none, 0, 0, 1, 1), 0.004f) << "still clouds at 0 percent";
  float before = 0;
  for (const std::string mode : {"NN", "", "MMMMMMM"}) {
    const kit::Image image = render("volumetric_clouds", up, {"--mode", mode});
    int covered = 0;
    for (size_t i = 0; i < image.rgba.size(); i += 4) covered += std::abs(image.rgba[i] - none.rgba[i]) > 5;
    const float part = float(covered) / float(image.width * image.height);
    EXPECT_GT(part, before) << mode;
    before = part;
  }
  EXPECT_GT(before, 0.97f);
}
TEST_F(volumetric_clouds, EveningShadowsAreBlue) {
  // The sides of the towers that face the camera do not see the evening sun; the others do.
  const kit::Image evening = render("volumetric_clouds", {"--mode", "CNNNNN", "--samples", "0"}),
                   noon = render("volumetric_clouds", {"--mode", "XNNNNN", "--samples", "0"});
  const vec3 shadow = mean(evening, 0.735f, 0.72f, 0.775f, 0.85f), day = mean(noon, 0, 0, 1, 0.3f), dusk = mean(evening, 0, 0.35f, 1, 0.5f);
  EXPECT_GT(shadow.b, 1.4f * shadow.r) << shadow;
  EXPECT_GT(day.b, 1.3f * day.r) << day;
  EXPECT_GT(dusk.r / dusk.b, 1.5f * day.r / day.b) << dusk;
}
TEST_F(volumetric_clouds, FromAboveTheCloudsHideTheGround) {
  const std::string above = "0,130,30,0,0,0";
  const kit::Image full = render("volumetric_clouds", {"--mode", "MMMMM", "--camera", above}), none = render("volumetric_clouds", {"--mode", "NNNNN", "--camera", above});
  EXPECT_GT(light(around(full, 0.5f, 0.5f, 0.1f)), light(around(none, 0.5f, 0.5f, 0.1f)) + 0.1f);
  EXPECT_LT(detail(full, 0.3f, 0.3f, 0.7f, 0.7f), 0.5f * detail(none, 0.3f, 0.3f, 0.7f, 0.7f));
}

EXAMPLE(texture_filtering);
TEST_F(texture_filtering, FarPartOfTheBoard) {
  auto far = [](const std::string& mode) { return render("texture_filtering", {"--mode", mode, "--samples", "0"}); };
  const kit::Image nearest = far("X"), mipmaps = far("B"), sharp = far("B4");
  // The strip just below the horizon.
  const float a = detail(nearest, 0, 0.415f, 1, 0.45f), b = detail(mipmaps, 0, 0.415f, 1, 0.45f);
  EXPECT_GT(a, 0.15f);
  EXPECT_LT(b, 0.02f);
  const vec3 grey = mean(mipmaps, 0, 0.415f, 1, 0.45f);
  EXPECT_TRUE(near(grey, vec3(0.53f, 0.58f, 0.62f), 0.08f)) << grey;
  EXPECT_GT(detail(sharp, 0, 0.45f, 1, 0.55f), 1.2f * detail(mipmaps, 0, 0.45f, 1, 0.55f));
}
TEST_F(texture_filtering, FilterAndAnisotropyAreIndependent) {
  for (const auto& [one, other] : {std::pair{"X4", "4X"}, {"C2", "X2C"}, {"B3V", "V3"}, {"4B1", "B"}})
    EXPECT_EQ(render("texture_filtering", {"--mode", one}).rgba, render("texture_filtering", {"--mode", other}).rgba) << one;
}

EXAMPLE(tessellation_shader);
TEST_F(tessellation_shader, LevelsDivideFurther) {
  float before = 0;
  for (const char* mode : {"M1", "M3", "M6", "M9"}) {  // more lines, more dark pixels
    const float ink = 1 - light(mean(render("tessellation_shader", {"--mode", mode})));
    EXPECT_GT(ink, before) << mode;
    before = ink;
  }
}

EXAMPLE(volumetric_light);
TEST_F(volumetric_light, BeamsNeedShadows) {
  const kit::Image beams = render("volumetric_light"), off = render("volumetric_light", {"--mode", "O"});
  EXPECT_GT(difference(beams, off), 0.03f);
  // More steps make the picture smoother, not brighter.
  const kit::Image few = render("volumetric_light", {"--mode", "- - -"}), more = render("volumetric_light", {"--mode", "+ + + +"});
  EXPECT_TRUE(near(mean(few), mean(more), 0.02f)) << mean(few) << mean(more);
  EXPECT_LT(difference(few, more), 0.04f);
}
TEST_F(volumetric_light, BeamsEndAtTheFirstSurface) {
  // The eye is 0.6 in front of a column: hardly any fog lies between.
  const std::string view = "-1.1,2,7.5,0,2,7.5";
  EXPECT_LT(difference(render("volumetric_light", {"--camera", view, "--size", "64x64"}),
                       render("volumetric_light", {"--camera", view, "--size", "64x64", "--mode", "O"})), 0.10f);
}

EXAMPLE(deferred_shading);
TEST_F(deferred_shading, SamePictureAsTheSimpleWay) {
  for (const char* time : {"0", "3"})
    EXPECT_LT(difference(render("deferred_shading", {"--time", time}), render("deferred_shading", {"--time", time, "--mode", "F"})), 0.002f);
}
TEST_F(deferred_shading, StoredPictures) {
  const Look look{{{-7.5f, 3.2f, 10.5f}, {1.5f, 0.6f, -2.0f}}};
  const vec3 ground = look.colour(render("deferred_shading", look, {"--mode", "3"}), {-4.4f, 0, 5.6f}, 0.004f);
  EXPECT_TRUE(near(ground, vec3(0.5f, 1, 0.5f), 0.01f)) << ground;
  const kit::Image depth = render("deferred_shading", look, {"--mode", "5"}), places = render("deferred_shading", look, {"--mode", "2"});
  EXPECT_GT(look.colour(depth, {-4.4f, 0, 6.4f}, 0.003f).r, look.colour(depth, {-0.5f, 0, -1}, 0.003f).r + 0.1f);
  const vec3 left = look.colour(places, {-4.4f, 0, 5.6f}, 0.003f), right = look.colour(places, {-0.5f, 0, -1}, 0.003f);
  EXPECT_GT(right.r, left.r + 0.1f);  // x
  EXPECT_LT(right.b, left.b - 0.1f);  // z
}
TEST_F(deferred_shading, ManyColouredLamps) {
  const kit::Image result = render("deferred_shading");
  int red = 0, green = 0, blue = 0;
  for (size_t i = 0; i < result.rgba.size(); i += 4) {
    const int r = result.rgba[i], g = result.rgba[i + 1], b = result.rgba[i + 2];
    red += r > 60 && r > g + 25 && r > b;
    green += g > 60 && g > r + 25 && g > b;
    blue += b > 60 && b > g + 25 && b > r;
  }
  EXPECT_GT(red, 500);
  EXPECT_GT(green, 500);
  EXPECT_GT(blue, 500);
}

EXAMPLE(pbr_lighting);
TEST_F(pbr_lighting, SevenBySevenMaterials) {
  const Look look{{{0, 4.6f, 11.2f}, {0, 4.05f, 0}}};
  const kit::Image image = render("pbr_lighting", look, {"--size", "960x540"});
  auto ball = [&](int column, int row, const kit::Image& from) {
    const glm::vec2 p = look.at({(float(column) - 3) * 1.12f, 0.7f + float(row) * 1.12f, 0});
    return std::pair{mean(from, p.x - 0.012f, p.y - 0.021f, p.x + 0.012f, p.y + 0.021f),
                     sharpness(from, p.x - 0.017f, p.y - 0.030f, p.x + 0.017f, p.y + 0.030f)};
  };
  for (int row = 0; row < 7; ++row)
    for (int a = 0; a < 7; ++a)
      for (int b = a + 1; b < 7; ++b)
        EXPECT_GT(glm::distance(ball(a, row, image).first, ball(b, row, image).first), 0.004f) << row << ": " << a << " " << b;
  // Smooth balls show small lights and the room, rough ones a soft change.
  for (int column = 0; column < 7; ++column) EXPECT_GT(ball(column, 0, image).second, 1.5f * ball(column, 6, image).second) << column;
  const vec3 gold = ball(6, 3, image).first;
  EXPECT_GT(gold.r, 1.4f * gold.b) << gold;
  const vec3 ground = look.colour(image, {0, 0, 1.8f}, 0.01f);
  EXPECT_GT(light(ground), 0.2f) << ground;
}

EXAMPLE(magic_effects);
TEST_F(magic_effects, LightningComesAndGoes) {
  for (int number = 1; number < 5; ++number) {
    const float moment = strikeMoment(number, 1);
    auto sky = [&](float time) { return light(mean(render("magic_effects", {"--mode", "3", "--time", std::to_string(time)}), 0, 0, 1, 0.3f)); };
    EXPECT_GT(sky(moment + 0.03f), sky(moment - 0.03f) + 0.01f) << number;
  }
}
TEST_F(magic_effects, SpellsGrow) {
  const Look look{{{0.8f, 3.4f, 8.6f}, {0, 1.55f, 0}}};
  auto at = [&](const char* mode, const char* time) { return render("magic_effects", look, {"--mode", mode, "--time", time}); };
  EXPECT_GT(light(look.colour(at("1", "3"), {0, 2, 0}, 0.02f)), light(look.colour(at("1", "0.4"), {0, 2, 0}, 0.02f)) + 0.1f) << "fire does not rise";
  EXPECT_GT(light(look.colour(at("2", "3"), {0, 1.2f, 0}, 0.02f)), light(look.colour(at("2", "0.1"), {0, 1.2f, 0}, 0.02f)) + 0.1f) << "crystals do not grow";
  const vec3 aura = look.colour(at("5", "3"), {0.95f, 0.5f, 0.3f}, 0.01f);
  EXPECT_GT(aura.g, 1.3f * std::max(aura.r, aura.b)) << aura;
  EXPECT_GT(difference(at("4", "3"), at("4", "4")), 1e-3f) << "the signs do not turn";
}

// ---------------------------------------------------------------- command line and errors

struct Start : testing::Test {
  static const Where noDisplay() { return {"", {}, {"DISPLAY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR"}}; }
};

TEST_F(Start, WithoutDisplay) {
  for (const auto& [name, program] : programs()) {
    const Finished result = start(program, {}, noDisplay());
    EXPECT_EQ(result.status, 1) << name;
    EXPECT_NE(result.err.find(name + ": no display; use --render FILE"), std::string::npos) << result.err;
    EXPECT_EQ(result.out, "");
  }
}

TEST_F(Start, TextsNeedNoDisplay) {
  for (const auto& [name, program] : programs()) {
    const Finished help = start(program, {"--help"}, noDisplay()), keys = start(program, {"--keys"}, noDisplay()),
                   version = start(program, {"--version"}, noDisplay());
    EXPECT_EQ(help.status + keys.status + version.status, 0) << name;
    EXPECT_EQ(help.out.rfind(name + ": ", 0), 0u) << help.out;
    EXPECT_NE(keys.out.find("Escape"), std::string::npos);
    EXPECT_EQ(version.out, name + " 1.0\n");
    // No two entries for one key.
    std::set<std::string> seen;
    for (const KeyLine& key : ownKeys(name)) EXPECT_TRUE(seen.insert(key.key).second) << name << " " << key.key;
  }
}

TEST_F(Start, WrongUseHasStatusTwo) {
  const std::string program = programs().front().second;
  for (const std::vector<std::string>& arguments : std::vector<std::vector<std::string>>{
           {"--none"}, {"--size", "1x1"}, {"--mode", "Q"}, {"--render"}, {"x"}, {"--samples", "3", "--help"}}) {
    const Finished result = start(program, arguments, noDisplay());
    EXPECT_EQ(result.status, 2) << arguments[0];
    EXPECT_FALSE(result.err.empty());
    EXPECT_EQ(result.err.find('\n'), result.err.size() - 1) << "more than one line: " << result.err;
    EXPECT_EQ(result.out, "");
  }
}

TEST_F(Start, ProblemsHaveStatusOne) {
  if (noOpenGL) GTEST_SKIP() << "no OpenGL without a display on this computer";
  const std::string program = programs().front().second, file = scratch() / "p.png", small = "--size=32x32";
  EXPECT_EQ(start(program, {"--render", "/none/p.png", small}).status, 1);
  EXPECT_EQ(start(program, {"--render", scratch(), small}).status, 1);
  const Finished full = start(program, {"--render", "/dev/full", small});
  EXPECT_EQ(full.status, 1);
  EXPECT_NE(full.err.find("No space left"), std::string::npos) << full.err;
  EXPECT_EQ(start("/bin/sh", {"-c", "'" + program + "' --keys > /dev/full"}).status, 1);
  EXPECT_EQ(start(program, {"--shaders", "/none", "--render", file, small}).status, 1);
  EXPECT_EQ(start(program, {"--shaders", scratch(), "--render", file, small}).status, 1);
  // A closed pipe: the reader takes one byte and goes.
  const Finished pipe = start("/bin/sh", {"-c", "{ '" + program + "' --render - " + small + "00; echo $? >&2; } | head -c 1"});
  EXPECT_NE(pipe.err.find("1\n"), std::string::npos) << pipe.err;
  EXPECT_FALSE(std::filesystem::exists(file));
  // A file that is not allowed to become that long: a message and no rest, not the end by a signal.
  const std::string folder = scratch() / "limited";
  std::filesystem::create_directory(folder);
  const Finished limited = start("/bin/sh", {"-c", "ulimit -f 1; '" + program + "' --size=200x200 --render '" + folder + "/p.png' 2>&1 | cat; ls -a '" + folder + "'"});
  EXPECT_NE(limited.out.find("File too large"), std::string::npos) << limited.out;
  EXPECT_EQ(limited.out.find("part"), std::string::npos) << limited.out;
}

TEST_F(Start, MessageNamesTheMissingVersion) {
  if (noOpenGL) GTEST_SKIP() << "no OpenGL without a display on this computer";
  for (const auto& [name, wanted] : {std::pair{"triangle", "3.3"}, {"tessellation_shader", "4.0"}}) {
    if (programOf(name).empty()) continue;
    const Finished result = start(programOf(name), {"--render", "/dev/null"}, {"", {{"MESA_GL_VERSION_OVERRIDE", "3.2"}, {"MESA_GLSL_VERSION_OVERRIDE", "150"}}, {}});
    if (result.status == 0) GTEST_SKIP() << "this driver does not play an old one";
    EXPECT_EQ(result.status, 1);
    EXPECT_NE(result.err.find(std::string("OpenGL ") + wanted), std::string::npos) << result.err;
    EXPECT_NE(result.err.find("3.2"), std::string::npos) << result.err;
  }
}

TEST_F(Start, PictureToStandardOutput) {
  if (noOpenGL) GTEST_SKIP() << "no OpenGL without a display on this computer";
  const std::string program = programs().front().second, file = scratch() / "p.ppm";
  const Finished out = start(program, {"--render", "-", "--size", "40x30"});
  EXPECT_EQ(out.status, 0);
  ASSERT_EQ(start(program, {"--render", file, "--size", "40x30"}).status, 0);
  std::ifstream in(file, std::ios::binary);
  std::ostringstream text;
  text << in.rdbuf();
  EXPECT_EQ(out.out, text.str());
  const kit::Image image = kit::readImage(file);
  EXPECT_EQ(image.width, 40);
  EXPECT_EQ(image.height, 30);
}

TEST_F(Start, OwnShaders) {
  if (noOpenGL) GTEST_SKIP() << "no OpenGL without a display on this computer";
  if (programOf("triangle").empty()) GTEST_SKIP() << "triangle was not built";
  const std::filesystem::path folder = scratch() / "shaders";
  std::filesystem::create_directories(folder);
  const std::string file = folder / "triangle.frag", picture = scratch() / "own.png";
  std::ofstream(file) << "#version 330 core\nin vec3 blended;\nout vec4 colour;\nvoid main() { colour = vec4(0, blended.r + 1.0, 0, 1); }\n";
  ASSERT_EQ(start(programOf("triangle"), {"--shaders", folder, "--render", picture, "--size", "64x64"}).status, 0);
  EXPECT_TRUE(near(around(kit::readImage(picture), 0.5f, 0.5f), vec3(0, 1, 0)));
  std::ofstream(file) << "#version 330 core\nout vec4 colour;\nvoid main() { colour = mistake; }\n";
  const Finished result = start(programOf("triangle"), {"--shaders", folder, "--render", picture});
  EXPECT_EQ(result.status, 1);
  EXPECT_NE(result.err.find("triangle.frag:3: "), std::string::npos) << result.err;
}

TEST_F(Start, Info) {
  if (noOpenGL) GTEST_SKIP() << "no OpenGL without a display on this computer";
  const Finished result = start(programs().front().second, {"--info"}, noDisplay());
  EXPECT_EQ(result.status, 0) << result.err;
  EXPECT_EQ(result.out.rfind("OpenGL ", 0), 0u) << result.out;
}

TEST_F(Start, ManyAtOnce) {
  if (noOpenGL) GTEST_SKIP() << "no OpenGL without a display on this computer";
  std::vector<std::unique_ptr<Running>> all;
  for (int i = 0; i < 6; ++i)
    all.push_back(std::make_unique<Running>(programs()[size_t(i) % programs().size()].second,
                                            std::vector<std::string>{"--render", scratch() / "together.png", "--size", "64x64"}));
  for (const auto& each : all) EXPECT_EQ(each->wait().status, 0);
  EXPECT_NO_THROW(kit::readImage(scratch() / "together.png"));
}

std::string nameOf(const testing::TestParamInfo<std::string>& info) { return info.param; }
INSTANTIATE_TEST_SUITE_P(Examples, EveryExample, testing::ValuesIn(names()), nameOf);

}  // namespace

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  if (programs().empty()) {
    std::cerr << "no programs in " PROGRAM_LIST "\n";
    return 1;
  }
  const Finished first = start(programs().front().second, {"--render", "/dev/null", "--size", "16x16"});
  noOpenGL = first.status == 1 && first.err.find("without a display") != std::string::npos;
  return RUN_ALL_TESTS();
}
