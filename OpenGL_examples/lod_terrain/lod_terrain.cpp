// A large terrain with small triangles near the camera and large ones far away.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>

#include "kit/example.h"
#include "kit/heightgrid.h"
#include "kit/noise.h"
#include "rings.h"

namespace {

constexpr int kExtent = 1024;
constexpr float kEyeHeight = 0.5f;

class LodTerrain : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"lod_terrain", "rings of triangles that grow with the distance"};
    about.view = {{-150, 100, 260}, {40, 20, -40}};
    about.farPlane = 2500;
    about.nearPlane = 0.2f;
    about.moment = 3;
    about.background = {0.70f, 0.78f, 0.85f};
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.onOff(walking_, "Movement", {'N', "walking"}, {'M', "flying"});
    controls.onOff(sunMoves_, "Sun", {'V', "sun moves"}, {'B', "sun stands still"});
    controls.onOff(wire_, "Triangles", {'X', "wire frame"}, {'C', "surface"});
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"rings.vert", "ground.frag"});
    wallProgram_ = &stage.program({"wall.vert", "ground.frag"});
    const kit::Noise noise(stage.seed());
    ground_.emplace(kExtent + 1, kExtent + 1, 1.0f, [&](float x, float z) {
      // Folding the noise at zero gives sharp ridges; a wide wave decides where they are high.
      const float ridge = 1 - std::abs(noise.layers(x / 190, z / 190, 7)) * 2.6f;
      const float wide = 0.5f + 0.5f * noise.layers(x / 420 + 9, z / 420 - 4, 2);
      return 95 * std::max(ridge, 0.0f) * wide * wide + 6 * noise.layers(x / 40, z / 40, 4);
    });

    heights_ = kit::Texture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, kExtent + 1, kExtent + 1, 0, GL_RED, GL_FLOAT, ground_->heights().data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    // The light uses normals of the full detail everywhere. So it does not change when triangles do.
    std::vector<glm::vec3> normals;
    normals.reserve(size_t(kExtent + 1) * size_t(kExtent + 1));
    for (int row = 0; row <= kExtent; ++row)
      for (int column = 0; column <= kExtent; ++column) normals.push_back(ground_->normal(column, row));
    normals_ = kit::Texture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, kExtent + 1, kExtent + 1, 0, GL_RGB, GL_FLOAT, normals.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    array_ = kit::VertexArray::make();
    corners_ = kit::Buffer(GL_ARRAY_BUFFER);
    array_.floats(corners_, 0, 3, sizeof(glm::vec3), 0);
    indices_ = kit::Buffer(GL_ELEMENT_ARRAY_BUFFER);
    glBindVertexArray(0);
    wall_ = kit::Mesh(ground_->wall(5, 12));
  }

  void step(double seconds) override {
    if (sunMoves_) sun_ += seconds * 0.3;
  }

  void guide(kit::Camera& camera) override {
    camera.level = walking_;
    camera.speed = walking_ ? 7.0f : 60.0f;
    if (!walking_) return;
    const float most = kExtent / 2 - 2;  // two units before the wall
    const float x = std::clamp(camera.eye().x, -most, most), z = std::clamp(camera.eye().z, -most, most);
    // Around the camera the corners stand still on the points of the grid, so this is the drawn ground.
    camera.place({x, ground_->at(x, z) + kEyeHeight, z});
  }

  void draw(const kit::Frame& frame) override {
    const float half = kExtent / 2;
    if (rings_.follow(glm::vec2(frame.eye.x, frame.eye.z) + half)) {
      array_.bind();
      corners_.fill(rings_.corners(), GL_STREAM_DRAW);
      indices_.fill(rings_.indices(), GL_STREAM_DRAW);
      glBindVertexArray(0);
    }
    for (kit::Program* program : {program_, wallProgram_})
      program->set("clipFromWorld", frame.clipFromWorld)
          .set("eye", frame.eye)
          .set("toSun", glm::normalize(glm::vec3(std::cos(sun_ + 2), 0.6, std::sin(sun_ + 2))))
          .set("haze", about().background)
          .set("normals", normals_)
          .set("wire", wire_)
          .set("extent", rings_.extent());
    program_->set("heights", heights_).set("centre", rings_.centre());

    if (wire_) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    array_.bind();
    program_->prepare();
    glDrawElements(GL_TRIANGLES, GLsizei(rings_.indices().size()), GL_UNSIGNED_INT, nullptr);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (!wire_) wall_.draw(*wallProgram_);
  }

  std::string statistics() const override {
    return std::to_string(rings_.indices().size() / 3) + " triangles in " + std::to_string(rings_.levels()) +
           " rings; the full grid has " + std::to_string(2L * kExtent * kExtent);
  }

 private:
  bool walking_ = false, sunMoves_ = true, wire_ = false;
  double sun_ = 0;
  kit::Program *program_ = nullptr, *wallProgram_ = nullptr;
  std::optional<kit::HeightGrid> ground_;
  Rings rings_{kExtent};
  kit::Texture heights_, normals_;
  kit::VertexArray array_;
  kit::Buffer corners_, indices_;
  kit::Mesh wall_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<LodTerrain>(argc, argv); }
