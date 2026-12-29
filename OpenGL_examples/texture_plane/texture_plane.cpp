// A picture on a surface: texture coordinates, upload, and which way round it lies.
#include <glm/gtc/matrix_transform.hpp>

#include "kit/error.h"
#include "kit/example.h"
#include "kit/strokes.h"

namespace {

constexpr float kTurnSeconds = 24;

// A picture on which every mistake can be seen: mirrored, upside down, or turned.
kit::Image signpost() {
  const int size = 512;
  kit::Image image(size, size);
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      uint8_t* pixel = image.at(x, y);
      const bool edge = x < 10 || y < 10 || x >= size - 10 || y >= size - 10;
      pixel[0] = uint8_t(edge ? 36 : 250 - y / 8);
      pixel[1] = uint8_t(edge ? 58 : 236 - y / 6);
      pixel[2] = uint8_t(edge ? 82 : 205 - y / 5);
      pixel[3] = 255;
    }
  const glm::u8vec4 ink{36, 58, 82, 255}, red{196, 62, 48, 255};
  auto centred = [&](glm::vec2 middle, float height, const char* text, glm::u8vec4 colour, float width) {
    kit::drawText(image, middle - kit::textSize(height, text) * 0.5f, height, text, colour, width);
  };
  // Arrow up with TOP, arrow to the left with LEFT, and a large F.
  kit::drawStroke(image, {256, 150}, {256, 32}, 14, red);
  kit::drawStroke(image, {256, 32}, {222, 70}, 14, red);
  kit::drawStroke(image, {256, 32}, {290, 70}, 14, red);
  centred({360, 80}, 44, "TOP", red, 7);
  kit::drawStroke(image, {150, 300}, {32, 300}, 14, ink);
  kit::drawStroke(image, {32, 300}, {70, 266}, 14, ink);
  kit::drawStroke(image, {32, 300}, {70, 334}, 14, ink);
  centred({92, 380}, 36, "LEFT", ink, 6);
  centred({300, 320}, 240, "F", ink, 40);
  return image;
}

class TexturePlane : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"texture_plane", "a picture or a checkerboard on a turning square"};
    about.view = {{0, 5.2f, 2.2f}, {0, 0, 0.1f}};
    about.camera = kit::Camera::Kind::Orbit;
    about.background = {0.16f, 0.20f, 0.24f};
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine& line) override {
    controls.choice(shown_, "On the square", {{'1', "picture"}, {'2', "checkerboard"}});
    line.add("--image", "FILE", "show this picture (PNG or PPM) instead of the built-in one",
             [this](const std::string& name) {
               if (name.empty()) throw kit::UsageError("the name of the picture is empty");
               file_ = name;
             });
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"picture.vert", "picture.frag"});
    square_ = kit::Mesh(kit::plane(4, 4));

    const kit::Image picture = file_.empty() ? signpost() : kit::readImage(file_);
    GLint most = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
    if (picture.width > most || picture.height > most)
      throw kit::Error("'" + file_ + "' is larger than the " + std::to_string(most) + "x" + std::to_string(most) +
                       " pixels that this graphics card takes");
    const float width = float(picture.width), height = float(picture.height);
    shape_ = glm::vec3(width, 0, height) / std::max(width, height);
    shape_.y = 1;

    // A picture file starts with its top row, OpenGL with the lowest. Turning the rows around here
    // makes v = 1 the top edge.
    const kit::Image rows = kit::flipped(picture);
    picture_ = kit::Texture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, rows.width, rows.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rows.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);  // smaller copies for a square that is far away
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // Two by two pixels are a whole checkerboard, because the texture repeats.
    const std::vector<uint8_t> four = {235, 228, 210, 255, 62, 92, 110, 255, 62, 92, 110, 255, 235, 228, 210, 255};
    board_ = kit::Texture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, four.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  }

  void step(double seconds) override { turn_ += float(seconds) / kTurnSeconds; }

  void draw(const kit::Frame& frame) override {
    const bool board = shown_ == 1;
    const glm::mat4 turn = glm::rotate(glm::mat4(1), turn_ * glm::two_pi<float>(), glm::vec3(0, 1, 0));
    program_->set("clipFromModel", frame.clipFromWorld * glm::scale(turn, board ? glm::vec3(1) : shape_));
    program_->set("repeats", board ? 5.0f : 1.0f);
    program_->set("picture", board ? board_ : picture_);
    glEnable(GL_BLEND);  // a picture may be transparent
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    square_.draw(*program_);
    glDisable(GL_BLEND);
  }

 private:
  int shown_ = 0;
  std::string file_;
  kit::Program* program_ = nullptr;
  kit::Mesh square_;
  kit::Texture picture_, board_;
  glm::vec3 shape_{1};
  float turn_ = 0;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<TexturePlane>(argc, argv); }
