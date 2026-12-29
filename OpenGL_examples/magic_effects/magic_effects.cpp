// Five spells on a round stone, one at a time, with a glow around everything that is bright.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "lightning.h"

namespace {

enum Spell { Fire, Ice, Lightning, Circle, Aura };
constexpr int kFlames = 2600, kCrystals = 46, kMotes = 420;

class MagicEffects : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"magic_effects", "fire, ice, lightning, a magic circle and a healing aura"};
    about.view = {{0.8f, 3.4f, 8.6f}, {0, 1.55f, 0}};
    about.moment = 3.2;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(spell_, "Spell",
                    {{'1', "fire"}, {'2', "ice crystals"}, {'3', "lightning"}, {'4', "magic circle"}, {'5', "healing aura"}});
    controls.action('R', "Again", "start from the beginning", [this] { age_ = 0; });
  }

  void load(kit::Stage& stage) override {
    seed_ = stage.seed();
    stones_ = &stage.program({"stones.vert", "stones.frag"});
    flames_ = &stage.program({"flame.vert", "glow_dot.frag"});
    crystals_ = &stage.program({"crystal.vert", "crystal.frag"});
    sparks_ = &stage.program({"spark.vert", "spark.frag"});
    signs_ = &stage.program({"circle.vert", "circle.frag"});
    veil_ = &stage.program({"veil.vert", "veil.frag"});
    motes_ = &stage.program({"mote.vert", "glow_dot.frag"});
    bright_ = &stage.program({"fullscreen.vert", "bright.frag"});
    spread_ = &stage.program({"fullscreen.vert", "spread.frag"});
    together_ = &stage.program({"fullscreen.vert", "together.frag"});

    place_ = kit::Mesh(place());
    figure_ = kit::Mesh(figure());
    kit::MeshData crystal;  // a prism with six sides and a tip
    crystal.add(kit::cone(0.8f, 1.0f, 0.68f, 6), glm::vec3(0), glm::vec3(1));
    crystal.add(kit::cone(1.0f, 0, 0.32f, 6), glm::vec3(0, 0.68f, 0), glm::vec3(1));
    crystal_ = kit::Mesh(kit::faceted(crystal));
    square_ = kit::Mesh(kit::plane(2, 2));

    path_ = kit::VertexArray::make();
    pathData_ = kit::Buffer(GL_ARRAY_BUFFER);
    path_.floats(pathData_, 4, 3, sizeof(Spark), offsetof(Spark, from), true);
    path_.floats(pathData_, 5, 3, sizeof(Spark), offsetof(Spark, to), true);
    path_.floats(pathData_, 6, 2, sizeof(Spark), offsetof(Spark, width), true);  // width and light
    glBindVertexArray(0);
  }

  void step(double seconds) override {
    if (spell_ != last_) age_ = 0;  // a new spell begins at its beginning
    last_ = spell_;
    age_ += seconds;
  }

  void draw(const kit::Frame& frame) override {
    const float age = float(age_);
    if (scene_.size() == glm::ivec2(0)) scene_ = kit::Target({GL_RGBA16F}, true, frame.samples);
    scene_.resize(frame.size());
    flat_.resize(frame.size());
    for (kit::Target* half : {&half_[0], &half_[1]}) half->resize(glm::max(frame.size() / 2, glm::ivec2(1)));

    scene_.use();
    glClearColor(0.012f, 0.014f, 0.026f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const float flash = spell_ == Lightning ? prepareStrike(age) : 0;
    drawStones(frame, age, flash);

    // Light that is added: the order does not matter, and it does not hide what is behind.
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    switch (spell_) {
      case Fire: drawDots(*flames_, frame, age, kFlames); break;
      case Ice: break;
      case Lightning:
        if (flash > 0) {
          sparks_->set("clipFromWorld", frame.clipFromWorld).set("eye", frame.eye).set("flash", flash);
          path_.bind();
          sparks_->prepare();
          glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, sparkCount_);
        }
        break;
      case Circle:
        signs_->set("clipFromWorld", frame.clipFromWorld).set("age", age);
        square_.draw(*signs_);
        break;
      case Aura:
        veil_->set("clipFromWorld", frame.clipFromWorld).set("age", age).set("eye", frame.eye);
        kit::drawBare(*veil_, GL_TRIANGLE_STRIP, 130);
        drawDots(*motes_, frame, age, kMotes);
        break;
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, scene_.id());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, flat_.id());
    const glm::ivec2 size = frame.size();
    glBlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    addGlow(frame);
  }

 private:
  static kit::MeshData place() {
    kit::MeshData scene;
    scene.add(kit::plane(70, 70), glm::vec3(0), {0.20f, 0.23f, 0.18f});
    scene.add(kit::cone(3.6f, 3.4f, 0.16f, 48), glm::vec3(0), {0.40f, 0.40f, 0.43f});
    scene.add(kit::cone(3.0f, 2.9f, 0.14f, 48), glm::vec3(0, 0.16f, 0), {0.48f, 0.47f, 0.50f});
    for (int i = 0; i < 6; ++i) {
      const float around = glm::radians(60.0f * float(i) + 30);
      const glm::mat4 stand = glm::rotate(glm::translate(glm::mat4(1), glm::vec3(4.8f * std::sin(around), 0, 4.8f * std::cos(around))),
                                          around, glm::vec3(0, 1, 0));
      scene.add(kit::faceted(kit::cone(0.55f, 0.32f, 2.6f, 5)), stand, {0.36f, 0.36f, 0.40f});
    }
    return scene;
  }

  static kit::MeshData figure() {
    kit::MeshData body;
    const glm::vec3 cloth(0.42f, 0.36f, 0.30f), skin(0.72f, 0.56f, 0.44f);
    body.add(kit::cone(0.42f, 0.17f, 1.35f, 24), glm::vec3(0, 0.3f, 0), cloth);
    body.add(kit::sphere(0.21f, 20, 10), glm::vec3(0, 1.62f, 0), cloth);
    body.add(kit::sphere(0.17f, 24, 12), glm::vec3(0, 1.94f, 0), skin);
    for (const float side : {-1.0f, 1.0f}) {
      glm::mat4 arm = glm::translate(glm::mat4(1), glm::vec3(side * 0.17f, 1.62f, 0));
      arm = glm::rotate(arm, side * glm::radians(-128.0f), glm::vec3(0, 0, 1));
      body.add(kit::cone(0.09f, 0.06f, 0.72f, 12), arm, cloth);
    }
    return body;
  }

  void drawStones(const kit::Frame& frame, float age, float flash) {
    // Every spell is also a lamp for its surroundings.
    const float flicker = 1 + 0.12f * std::sin(age * 13) + 0.07f * std::sin(age * 29);
    const float grown = std::min(age * 0.8f, 1.0f);
    const glm::vec3 lamps[] = {glm::vec3(1.0f, 0.42f, 0.12f) * 5.5f * flicker * grown, glm::vec3(0.35f, 0.65f, 1.0f) * 2.4f * grown,
                               glm::vec3(0.62f, 0.70f, 1.0f) * 16.0f * flash, glm::vec3(0.75f, 0.42f, 1.0f) * 2.6f * grown,
                               glm::vec3(0.30f, 1.0f, 0.45f) * 3.4f * grown};
    const float heights[] = {1.4f, 0.9f, 2.2f, 0.7f, 1.6f};
    stones_->set("clipFromWorld", frame.clipFromWorld).set("lamp", glm::vec3(0, heights[spell_], 0)).set("lampLight", lamps[spell_]);
    place_.draw(*stones_);
    if (spell_ == Aura) figure_.draw(*stones_);
    if (spell_ == Ice) {
      crystals_->set("clipFromWorld", frame.clipFromWorld).set("eye", frame.eye).set("age", age);
      crystal_.drawCopies(*crystals_, kCrystals);
    }
  }

  void drawDots(kit::Program& program, const kit::Frame& frame, float age, int count) {
    const glm::mat4& view = frame.viewFromWorld;
    program.set("clipFromWorld", frame.clipFromWorld)
        .set("right", glm::vec3(view[0][0], view[1][0], view[2][0]))
        .set("up", glm::vec3(view[0][1], view[1][1], view[2][1]))
        .set("age", age);
    kit::drawBare(program, GL_TRIANGLE_STRIP, 4, count);
  }

  // Brightness of the strike that is visible now, 0 if there is none.
  float prepareStrike(float age) {
    for (int number = int(age); number >= 0 && number >= int(age) - 1; --number) {
      const float since = age - strikeMoment(number, seed_);
      if (since < 0) continue;
      if (since > 0.42f) return 0;
      if (number != strikeNumber_) {
        const std::vector<Spark> sparks = strike(number, seed_);
        pathData_.fill(sparks, GL_DYNAMIC_DRAW);
        sparkCount_ = GLsizei(sparks.size());
        strikeNumber_ = number;
      }
      return std::exp(-since * 7) * (0.75f + 0.25f * std::cos(since * 75));
    }
    return 0;
  }

  // Bright parts are blurred at half size and added again: once narrow, once wide.
  void addGlow(const kit::Frame& frame) {
    half_[0].use();
    bright_->set("picture", flat_.colour());
    kit::drawFullscreen(*bright_);
    for (const float radius : {0.006f, 0.020f}) {
      const glm::vec2 size(half_[0].size());
      for (int pass = 0; pass < 2; ++pass) {
        half_[1 - pass].use();
        spread_->set("picture", half_[pass].colour())
            .set("way", (pass == 0 ? glm::vec2(1, 0) : glm::vec2(0, 1)) / size)
            .set("radius", radius * size.y);
        kit::drawFullscreen(*spread_);
      }
    }
    frame.canvas.use();
    together_->set("picture", flat_.colour()).set("glow", half_[0].colour());
    kit::drawFullscreen(*together_);
  }

  int spell_ = Fire, last_ = Fire;
  double age_ = 0;
  unsigned seed_ = 1;
  int strikeNumber_ = -1;
  GLsizei sparkCount_ = 0;
  kit::Program *stones_ = nullptr, *flames_ = nullptr, *crystals_ = nullptr, *sparks_ = nullptr, *signs_ = nullptr,
               *veil_ = nullptr, *motes_ = nullptr, *bright_ = nullptr, *spread_ = nullptr, *together_ = nullptr;
  kit::Mesh place_, figure_, crystal_, square_;
  kit::VertexArray path_;
  kit::Buffer pathData_;
  kit::Target scene_, flat_{{GL_RGBA16F}, false}, half_[2] = {{{GL_RGBA16F}, false}, {{GL_RGBA16F}, false}};
};

}  // namespace

int main(int argc, char** argv) { return kit::run<MagicEffects>(argc, argv); }
