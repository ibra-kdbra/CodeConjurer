// Many lights at a small price: first store what is visible, then light only the pixels near each lamp.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "kit/noise.h"

namespace {

constexpr int kLamps = 48;

class DeferredShading : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"deferred_shading", "a hall with 48 moving lamps, drawn in two steps"};
    about.view = {{-7.5f, 3.2f, 10.5f}, {1.5f, 0.6f, -2.0f}};
    about.speed = 5;
    about.farPlane = 60;
    about.moment = 1.5;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(shown_, "Shown",
                    {{'1', "result"}, {'2', "stored positions"}, {'3', "stored normals"}, {'4', "stored colours"}, {'5', "stored depth"}});
    controls.toggle(simple_, "Comparison", 'F', "one step: all lamps for every surface", "two steps: store, then light");
  }

  void load(kit::Stage& stage) override {
    store_ = &stage.program({"hall.vert", "store.frag"});
    everywhere_ = &stage.program({"fullscreen.vert", "ambient.frag"});
    nearby_ = &stage.program({"reach.vert", "nearby.frag"});
    oneStep_ = &stage.program({"hall.vert", "one_step.frag"});
    show_ = &stage.program({"fullscreen.vert", "show.frag"});
    marks_ = &stage.program({"mark.vert", "mark.frag"});
    hall_ = kit::Mesh(hall());
    ball_ = kit::Mesh(kit::sphere(1, 12, 6));
    reach_ = kit::Mesh(kit::box(glm::vec3(2)));

    kit::Random random(stage.seed());
    for (int i = 0; i < kLamps; ++i) {
      Lamp lamp;
      lamp.middle = {random.in(-9.5f, 9.5f), random.in(0.4f, 3.4f), random.in(-9.5f, 9.5f)};
      lamp.radius = random.in(0.6f, 1.8f);
      lamp.speed = random.in(0.4f, 1.3f) * (random.in(0, 1) < 0.5f ? -1.0f : 1.0f);
      lamp.angle = random.in(0, 6.28f);
      lamps_.push_back(lamp);
      // Strong colours: one part of the colour circle for each lamp.
      const float hue = 6.2831853f * float(i) / kLamps * 5;
      colours_.push_back((glm::vec3(0.55f) + 0.5f * glm::cos(glm::vec3(hue, hue + 2.1f, hue + 4.2f))) * 1.7f);
    }
  }

  void step(double seconds) override {
    for (Lamp& lamp : lamps_) lamp.angle += lamp.speed * float(seconds);
  }

  void draw(const kit::Frame& frame) override {
    std::vector<glm::vec4> places;  // and how far the light reaches
    for (const Lamp& lamp : lamps_)
      places.push_back({lamp.middle + lamp.radius * glm::vec3(std::cos(lamp.angle), 0.3f * std::sin(2 * lamp.angle), std::sin(lamp.angle)), 3.6f});

    light_.resize(frame.size());
    stored_.resize(frame.size());
    timers_[simple_].start();
    if (simple_) drawInOneStep(frame, places);
    else drawInTwoSteps(frame, places);
    timers_[simple_].stop();

    frame.canvas.use();
    show_->set("light", light_.colour())
        .set("positions", stored_.colour(0))
        .set("normals", stored_.colour(1))
        .set("colours", stored_.colour(2))
        .set("depths", stored_.depth())
        .set("limits", glm::vec2(frame.nearPlane, frame.farPlane))
        .set("shown", shown_);
    kit::drawFullscreen(*show_);
  }

  std::string statistics() const override {
    return "two steps: " + timers_[0].text() + "\none step: " + timers_[1].text();
  }

 private:
  struct Lamp {
    glm::vec3 middle;
    float radius, speed, angle;
  };

  static kit::MeshData hall() {
    kit::MeshData scene;
    for (int z = 0; z < 10; ++z)
      for (int x = 0; x < 10; ++x)
        scene.add(kit::plane(2.2f, 2.2f), glm::vec3(float(x) * 2.2f - 9.9f, 0, float(z) * 2.2f - 9.9f),
                  (x + z) % 2 ? glm::vec3(0.62f, 0.60f, 0.58f) : glm::vec3(0.40f, 0.41f, 0.44f));
    for (int z = 0; z < 5; ++z)
      for (int x = 0; x < 5; ++x) {
        const glm::vec3 place(float(x) * 4.4f - 8.8f, 0, float(z) * 4.4f - 8.8f);
        if ((x + z) % 2 == 0) {
          scene.add(kit::cone(0.45f, 0.38f, 3.4f, 24), place, {0.78f, 0.74f, 0.68f});
          scene.add(kit::box({1.1f, 0.3f, 1.1f}), place + glm::vec3(0, 3.5f, 0), {0.70f, 0.66f, 0.60f});
        } else if (x % 2 == 0) {
          scene.add(kit::sphere(0.8f, 40, 20), place + glm::vec3(0, 0.8f, 0), {0.85f, 0.85f, 0.88f});
        } else {
          scene.add(kit::box(glm::vec3(1.3f)), glm::rotate(glm::translate(glm::mat4(1), place + glm::vec3(0, 0.65f, 0)), float(x + z), glm::vec3(0, 1, 0)),
                    {0.75f, 0.62f, 0.48f});
        }
      }
    return scene;
  }

  // Step one draws the scene once and stores, for every pixel, all that a lamp needs to know about the
  // surface. Step two draws, for every lamp, a box around the space that its light reaches: only pixels
  // inside the box are calculated.
  void drawInTwoSteps(const kit::Frame& frame, const std::vector<glm::vec4>& places) {
    stored_.use();
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    store_->set("clipFromWorld", frame.clipFromWorld);
    hall_.draw(*store_);
    drawMarks(frame, places, 0);

    light_.use();
    everywhere_->set("normals", stored_.colour(1)).set("colours", stored_.colour(2));
    kit::drawFullscreen(*everywhere_);
    nearby_->set("clipFromWorld", frame.clipFromWorld)
        .set("eye", frame.eye)
        .set("lampPlaces", places)
        .set("lampColours", colours_)
        .set("positions", stored_.colour(0))
        .set("normals", stored_.colour(1))
        .set("colours", stored_.colour(2));
    // The light of all lamps adds up. The far sides of the boxes are drawn, because they are visible
    // also when the eye is inside a box.
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glDisable(GL_DEPTH_TEST);
    reach_.drawCopies(*nearby_, kLamps);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
  }

  // The usual way: every surface that is drawn asks all lamps, even if another surface covers it later.
  void drawInOneStep(const kit::Frame& frame, const std::vector<glm::vec4>& places) {
    light_.use();
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    oneStep_->set("clipFromWorld", frame.clipFromWorld).set("eye", frame.eye).set("lampPlaces", places).set("lampColours", colours_);
    hall_.draw(*oneStep_);
    drawMarks(frame, places, 1);
  }

  void drawMarks(const kit::Frame& frame, const std::vector<glm::vec4>& places, int simple) {
    marks_->set("clipFromWorld", frame.clipFromWorld).set("lampPlaces", places).set("lampColours", colours_).set("simple", simple == 1);
    ball_.drawCopies(*marks_, kLamps);
  }

  int shown_ = 0;
  bool simple_ = false;
  std::vector<Lamp> lamps_;
  std::vector<glm::vec3> colours_;
  kit::Program *store_ = nullptr, *everywhere_ = nullptr, *nearby_ = nullptr, *oneStep_ = nullptr, *show_ = nullptr, *marks_ = nullptr;
  kit::Mesh hall_, ball_, reach_;
  kit::Target stored_{{GL_RGBA16F, GL_RGBA16F, GL_RGBA8}, true};  // position, normal, colour
  kit::Target light_{{GL_RGBA16F}, true};
  kit::GpuTimer timers_[2];
};

}  // namespace

int main(int argc, char** argv) { return kit::run<DeferredShading>(argc, argv); }
