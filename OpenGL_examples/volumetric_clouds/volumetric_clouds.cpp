// Clouds as a cube of numbers: every view ray walks through it and collects light.
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "kit/noise.h"

namespace {

constexpr int kCube = 64;

// Layers of smooth noise in a cube whose opposite sides fit together, so it can be repeated for ever.
std::vector<uint8_t> cloudCube(unsigned seed) {
  std::vector<float> sum(size_t(kCube) * kCube * kCube, 0.0f);
  float weight = 0.5f;
  for (int cells = 4; cells <= 32; cells *= 2) {
    std::vector<float> corners(size_t(cells) * size_t(cells) * size_t(cells));
    kit::Random random(seed + unsigned(cells));
    for (float& corner : corners) corner = random.in(0, 1);
    auto corner = [&](int x, int y, int z) {
      return corners[size_t(((z % cells) * cells + y % cells) * cells + x % cells)];
    };
    // Place between the corners for each of the 64 rows; it is the same along all three axes.
    struct Between {
      int cell;
      float part;
    };
    std::vector<Between> between;
    for (int i = 0; i < kCube; ++i) {
      const float at = float(i) * float(cells) / kCube, part = at - std::floor(at);
      between.push_back({int(at), part * part * (3 - 2 * part)});
    }
    size_t i = 0;
    for (const Between& z : between)
      for (const Between& y : between)
        for (const Between& x : between) {
          auto line = [&](int dy, int dz) {
            return glm::mix(corner(x.cell, y.cell + dy, z.cell + dz), corner(x.cell + 1, y.cell + dy, z.cell + dz), x.part);
          };
          sum[i++] += weight * glm::mix(glm::mix(line(0, 0), line(1, 0), y.part), glm::mix(line(0, 1), line(1, 1), y.part), z.part);
        }
    weight *= 0.55f;
  }
  // Stretch to the whole range from 0 to 255.
  const auto [least, most] = std::minmax_element(sum.begin(), sum.end());
  std::vector<uint8_t> cube;
  cube.reserve(sum.size());
  for (const float value : sum) cube.push_back(uint8_t(255 * (value - *least) / (*most - *least) + 0.5f));
  return cube;
}

class VolumetricClouds : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"volumetric_clouds", "a layer of clouds above a town of towers"};
    about.view = {{-26, 9, 78}, {4, 27, 0}};
    about.fieldOfView = 58;
    about.farPlane = 1500;
    about.nearPlane = 0.3f;
    about.speed = 25;
    about.moment = 2;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.dial(amount_, "Clouds", {'N', "fewer clouds"}, {'M', "more clouds"}, {0, 1, 0.1f},
                  [this] { return std::to_string(int(std::lround(amount_ * 100))) + " percent clouds"; });
    controls.choice(hour_, "Hour", {{'X', "noon"}, {'C', "evening"}});
  }

  void load(kit::Stage& stage) override {
    land_ = &stage.program({"land.vert", "land.frag"});
    clouds_ = &stage.program({"fullscreen.vert", "clouds.frag"});
    depthOnly_ = &stage.program({"land.vert", "nothing.frag"});

    cube_ = kit::Texture(GL_TEXTURE_3D);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_R8, kCube, kCube, kCube, 0, GL_RED, GL_UNSIGNED_BYTE, cloudCube(stage.seed()).data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);  // repeats in all directions by default

    kit::Random random(stage.seed());
    kit::MeshData land;
    land.add(kit::plane(2400, 2400), glm::vec3(0), {0.30f, 0.38f, 0.20f});
    for (int z = -5; z <= 5; ++z)
      for (int x = -5; x <= 5; ++x) {
        if (random.in(0, 1) < 0.35f) continue;
        const float wide = random.in(3, 6), high = random.in(5, 26) * std::exp(-0.03f * float(x * x + z * z));
        const glm::vec3 place(float(x) * 10 + random.in(-1, 1), 0, float(z) * 10 + random.in(-1, 1));
        const glm::vec3 paint = glm::mix(glm::vec3(0.62f, 0.56f, 0.50f), glm::vec3(0.45f, 0.50f, 0.56f), random.in(0, 1));
        if (random.in(0, 1) < 0.3f) {
          land.add(kit::cone(wide / 2, wide / 2, high, 24), place, paint);
          land.add(kit::cone(wide * 0.56f, 0, wide * 0.8f, 24), place + glm::vec3(0, high, 0), {0.58f, 0.30f, 0.24f});
        } else {
          land.add(kit::box({wide, high, wide}), place + glm::vec3(0, high / 2, 0), paint);
          land.add(kit::box({wide * 0.6f, high * 0.25f, wide * 0.6f}), place + glm::vec3(0, high * 1.12f, 0), paint * 0.9f);
        }
      }
    landMesh_ = kit::Mesh(land);
  }

  void step(double seconds) override { time_ += seconds; }

  void draw(const kit::Frame& frame) override {
    // The clouds need to know where the first solid surface is.
    seen_.resize(frame.size());
    seen_.use();
    glClear(GL_DEPTH_BUFFER_BIT);
    depthOnly_->set("clipFromWorld", frame.clipFromWorld);
    landMesh_.draw(*depthOnly_);

    const bool evening = hour_ == 1;
    for (kit::Program* program : {land_, clouds_})
      program->set("cube", cube_)
          .set("amount", amount_)
          .set("time", float(time_))
          .set("eye", frame.eye)
          .set("toSun", glm::normalize(evening ? glm::vec3(0.75f, 0.17f, -0.65f) : glm::vec3(0.35f, 0.85f, -0.25f)))
          .set("sunlight", evening ? glm::vec3(1.35f, 0.56f, 0.20f) : glm::vec3(1.30f, 1.24f, 1.12f))
          .set("horizon", evening ? glm::vec3(0.62f, 0.34f, 0.28f) : glm::vec3(0.52f, 0.68f, 0.86f));
    clouds_->set("overhead", evening ? glm::vec3(0.07f, 0.11f, 0.27f) : glm::vec3(0.12f, 0.29f, 0.68f));
    frame.canvas.use();
    clouds_->set("worldFromClip", glm::inverse(frame.clipFromWorld)).set("seen", seen_.depth()).set("skyOnly", true);
    kit::drawFullscreen(*clouds_);
    land_->set("clipFromWorld", frame.clipFromWorld)
        .set("shade", evening ? glm::vec3(0.09f, 0.13f, 0.33f) : glm::vec3(0.30f, 0.38f, 0.50f));
    landMesh_.draw(*land_);

    clouds_->set("skyOnly", false);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_SRC_ALPHA);  // light of the cloud, plus what it lets through
    kit::drawFullscreen(*clouds_);
    glDisable(GL_BLEND);
  }

 private:
  float amount_ = 0.5f;
  double time_ = 0;  // a float would stand still after a day and a half
  int hour_ = 0;
  kit::Program *land_ = nullptr, *clouds_ = nullptr, *depthOnly_ = nullptr;
  kit::Texture cube_;
  kit::Mesh landMesh_;
  kit::Target seen_{{}, true};
};

}  // namespace

int main(int argc, char** argv) { return kit::run<VolumetricClouds>(argc, argv); }
