// One picture on a plane that is seen almost from the side, read with different filters.
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"

namespace {

class TextureFiltering : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"texture_filtering", "a large checkerboard at a flat angle, with four filters"};
    about.view = {{0, 2.2f, 30}, {0, -0.6f, 0}};
    about.farPlane = 1200;
    about.speed = 10;
    about.background = {0.66f, 0.76f, 0.86f};
    about.moment = 1;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(filter_, "Filter",
                    {{'X', "nearest"}, {'C', "linear"}, {'V', "nearest mipmap"}, {'B', "between mipmaps"}});
    controls.choice(level_, "Anisotropy",
                    {{'1', "anisotropy 1"}, {'2', "anisotropy 2"}, {'3', "anisotropy 4"}, {'4', "anisotropy 8"}});
    controls.onOff(turns_, "Board", {'M', "turning"}, {'N', "still"});
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"board.vert", "board.frag"});
    board_ = kit::Mesh(kit::plane(900, 900));

    const int side = 64;
    std::vector<uint8_t> pixels;
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x) {
        const bool dark = (x < side / 2) != (y < side / 2);
        for (const int value : {dark ? 30 : 240, dark ? 58 : 236, dark ? 96 : 222, 255}) pixels.push_back(uint8_t(value));
      }
    picture_ = kit::Texture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, side, side, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);  // 32x32, 16x16, ... 1x1

    // The filter belongs to the sampler, not to the picture: four samplers read the same texture.
    samplers_[0] = kit::Sampler(GL_NEAREST, GL_NEAREST, GL_REPEAT);
    samplers_[1] = kit::Sampler(GL_LINEAR, GL_LINEAR, GL_REPEAT);
    samplers_[2] = kit::Sampler(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST, GL_REPEAT);
    samplers_[3] = kit::Sampler(GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_REPEAT);

    if (kit::hasExtension("GL_EXT_texture_filter_anisotropic") || kit::hasExtension("GL_ARB_texture_filter_anisotropic"))
      glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &most_);
    else most_ = 0;
  }

  void step(double seconds) override {
    if (turns_) turn_ += float(seconds) * 0.12f;
  }

  void draw(const kit::Frame& frame) override {
    kit::Sampler& sampler = samplers_[filter_];
    if (most_ > 0) glSamplerParameterf(sampler.id(), GL_TEXTURE_MAX_ANISOTROPY, std::min(wanted(), most_));
    const glm::mat4 turn = glm::rotate(glm::mat4(1), turn_, glm::vec3(0, 1, 0));
    program_->set("clipFromModel", frame.clipFromWorld * turn)
        .set("repeats", 225.0f)  // one field is two units wide
        .set("picture", picture_, &sampler);
    board_.draw(*program_);
  }

  std::string status() const override {
    if (most_ < 0) return {};
    if (most_ == 0) return "this driver offers no anisotropy";
    return wanted() > most_ ? "this driver offers at most " + std::to_string(int(most_)) : "";
  }

 private:
  float wanted() const { return float(1 << level_); }

  int filter_ = 3, level_ = 0;
  bool turns_ = true;
  float turn_ = 0.3f;
  float most_ = -1;  // largest anisotropy of the driver, 0: none
  kit::Program* program_ = nullptr;
  kit::Mesh board_;
  kit::Texture picture_;
  kit::Sampler samplers_[4];
};

}  // namespace

int main(int argc, char** argv) { return kit::run<TextureFiltering>(argc, argv); }
