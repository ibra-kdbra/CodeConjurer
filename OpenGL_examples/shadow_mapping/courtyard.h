// The scene, its four lights and its shadow map. volumetric_light uses the same ones.
#pragma once
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/error.h"
#include "kit/example.h"

// A courtyard with columns around a stone ball. The ground is larger than the shadow map.
inline kit::MeshData courtyard() {
  kit::MeshData scene;
  scene.add(kit::plane(90, 90), glm::vec3(0), {0.62f, 0.58f, 0.50f});
  const glm::vec3 marble(0.80f, 0.76f, 0.68f), brick(0.62f, 0.34f, 0.26f), slate(0.40f, 0.46f, 0.52f);
  const kit::MeshData base = kit::box({1.3f, 0.3f, 1.3f}), shaft = kit::cone(0.42f, 0.34f, 3.6f, 20);
  for (int i = 0; i < 10; ++i) {
    const float angle = glm::radians(36.0f * float(i));
    const glm::vec3 place(7.5f * std::sin(angle), 0, 7.5f * std::cos(angle));
    scene.add(base, place + glm::vec3(0, 0.15f, 0), marble);
    scene.add(shaft, place + glm::vec3(0, 0.3f, 0), marble);
    // A beam of wood lies over every second pair of columns.
    if (i % 2 == 0) {
      const float next = angle + glm::radians(18.0f);
      const glm::vec3 middle(7.13f * std::sin(next), 4.05f, 7.13f * std::cos(next));
      scene.add(kit::box({5.6f, 0.35f, 0.9f}), glm::rotate(glm::translate(glm::mat4(1), middle), next, glm::vec3(0, 1, 0)),
                brick);
    } else {
      scene.add(kit::box({1.0f, 0.3f, 1.0f}), place + glm::vec3(0, 4.05f, 0), marble);
    }
  }
  scene.add(kit::cone(1.7f, 1.7f, 0.35f, 40), glm::vec3(0), slate);
  scene.add(kit::cone(0.5f, 0.8f, 0.9f, 24), glm::vec3(0, 0.35f, 0), slate);
  scene.add(kit::sphere(1.25f, 48, 24), glm::vec3(0, 2.4f, 0), {0.72f, 0.42f, 0.24f});
  return scene;
}

// Four lights, far away like the sun; the second one circles, the fourth one swings.
class CourtyardLights {
 public:
  explicit CourtyardLights(int chosen = 0) : chosen_(chosen) {}
  void bind(kit::Controls& controls) {
    controls.choice(chosen_, "Light",
                    {{'V', "light 1"}, {'B', "light 2 (moving)"}, {'N', "light 3"}, {'M', "light 4 (moving)"}});
  }
  void step(double seconds) {
    if (chosen_ == 1) circle_ += float(seconds) * 0.45f;
    if (chosen_ == 3) swing_ += float(seconds) * 0.6f;
  }
  glm::vec3 towards() const {
    switch (chosen_) {
      case 0: return glm::normalize(glm::vec3(-0.75f, 0.85f, 0.35f));
      case 1: return glm::normalize(glm::vec3(std::cos(circle_), 0.9f, std::sin(circle_)));
      case 2: return glm::normalize(glm::vec3(0.35f, 1.6f, -0.45f));
      default: return glm::normalize(glm::vec3(1.0f, 0.65f + 0.3f * std::sin(swing_), 0.2f));
    }
  }

 private:
  int chosen_;
  float circle_ = 2.6f, swing_ = -1.2f;
};

// The scene as the light sees it: for every direction only the depth of the nearest surface.
class ShadowMap {
 public:
  static constexpr float kRadius = 13;  // of the area around the origin that the map covers, in units

  void make(int side) {
    if (side == side_) return;
    side_ = side;
    depths_ = kit::Texture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, side, side, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    if (!framebuffer_) {
      GLuint id = 0;
      glGenFramebuffers(1, &id);
      framebuffer_ = kit::Handle<kit::deleteFramebuffer>(id);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depths_.id(), 0);
    glDrawBuffer(GL_NONE);  // there are no colours
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
      throw kit::Error("the driver refuses the framebuffer of the shadow map");

    // With this sampler the graphics card compares four depths itself and blends the four answers.
    // Outside the map it finds the largest depth, so everything there is lit.
    comparing_ = kit::Sampler(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_BORDER);
    const float farthest[4] = {1, 1, 1, 1};
    glSamplerParameterfv(comparing_.id(), GL_TEXTURE_BORDER_COLOR, farthest);
    glSamplerParameteri(comparing_.id(), GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(comparing_.id(), GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  }

  void draw(kit::Program& depthOnly, const kit::Mesh& scene, const glm::vec3& towards) {
    const glm::vec3 up = std::abs(towards.y) > 0.99f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    const glm::mat4 seen = glm::ortho(-kRadius, kRadius, -kRadius, kRadius, 0.0f, 4 * kRadius) *
                           glm::lookAt(towards * 2.0f * kRadius, glm::vec3(0), up);
    // From -1..1 to 0..1, the range of texture coordinates and depths.
    mapFromWorld_ = glm::translate(glm::mat4(1), glm::vec3(0.5f)) * glm::scale(glm::mat4(1), glm::vec3(0.5f)) * seen;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
    glViewport(0, 0, side_, side_);
    glClear(GL_DEPTH_BUFFER_BIT);
    depthOnly.set("clipFromWorld", seen);
    scene.draw(depthOnly);
  }

  const glm::mat4& mapFromWorld() const { return mapFromWorld_; }
  // For normals: the inverse transpose.
  glm::mat3 mapFromNormal() const { return glm::transpose(glm::inverse(glm::mat3(mapFromWorld_))); }
  const kit::Texture& depths() const { return depths_; }
  const kit::Sampler& comparing() const { return comparing_; }

 private:
  int side_ = 0;
  kit::Texture depths_;
  kit::Sampler comparing_;
  kit::Handle<kit::deleteFramebuffer> framebuffer_;
  glm::mat4 mapFromWorld_{1};
};

// The part that both examples share: keys, scene, map, and the values for shadow.glsl.
class ShadowScene {
 public:
  explicit ShadowScene(int light = 0) : lights(light) {}
  void bind(kit::Controls& controls) {
    controls.choice(filter_, "Shadow",
                    {{'E', "no shadow"},
                     {'R', "raw"},
                     {'T', "interpolated"},
                     {'Y', "mean of 3x3"},
                     {'U', "3x3 interpolated"},
                     {'F', "7x7 interpolated"},
                     {'G', "3x3 fast"}});
    lights.bind(controls);
    controls.toggle(fine_, "Shadow map", 'H', "map of 2048x2048", "map of 512x512");
  }
  void load(kit::Stage& stage) {
    depthOnly_ = &stage.program({"depth.vert", "depth.frag"});
    lit_ = &stage.program({"yard.vert", "yard.frag"});
    scene = kit::Mesh(courtyard());
  }
  void drawMap() {
    map.make(fine_ ? 2048 : 512);
    map.draw(*depthOnly_, scene, lights.towards());
  }
  void drawScene(const kit::Frame& frame, const glm::vec3& haze) {
    supply(*lit_);
    lit_->set("filterKind", filter_)
        .set("clipFromWorld", frame.clipFromWorld)
        .set("eye", frame.eye)
        .set("toLight", lights.towards())
        .set("mapFromNormal", map.mapFromNormal())
        .set("comparing", map.depths(), &map.comparing())
        .set("haze", haze);
    scene.draw(*lit_);
  }
  void drawDepth(const glm::mat4& clipFromWorld) {
    depthOnly_->set("clipFromWorld", clipFromWorld);
    scene.draw(*depthOnly_);
  }
  void supply(kit::Program& program) { program.set("depths", map.depths()).set("mapFromWorld", map.mapFromWorld()); }
  bool shadowed() const { return filter_ != 0; }

  CourtyardLights lights;
  kit::Mesh scene;
  ShadowMap map;

 private:
  int filter_ = 4;
  bool fine_ = false;
  kit::Program *depthOnly_ = nullptr, *lit_ = nullptr;
};
