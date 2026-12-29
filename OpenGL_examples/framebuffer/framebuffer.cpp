// The scene is drawn into a texture first; an effect turns that texture into the final picture.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/error.h"
#include "kit/example.h"

namespace {

enum Effect { Plain, Inverted, BlurSmall, BlurMedium, BlurLarge, Edges, BrokenGlass };

// A picture that OpenGL can draw into and that a shader can read afterwards.
class Layer {
 public:
  // For a scene: drawn with several samples per pixel and a depth buffer into a second memory;
  // resolve() puts the mean of the samples into the texture.
  void resizeForScene(glm::ivec2 size, int samples) {
    if (size == size_) return;
    resize(size);
    drawn_ = framebuffer();
    colours_ = memory(GL_RGBA8, GL_COLOR_ATTACHMENT0, samples);
    depths_ = memory(GL_DEPTH_COMPONENT24, GL_DEPTH_ATTACHMENT, samples);
    check();
  }

  // For the result of an effect: only the texture.
  void resize(glm::ivec2 size) {
    if (size == size_) return;
    size_ = size;
    picture_ = kit::Texture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.x, size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    // No mipmaps exist, so the filter must not ask for them. Clamping repeats the border pixel: a blur
    // near the border then does not mix in black, or the opposite side.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    into_ = framebuffer();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, picture_.id(), 0);
    check();
  }

  void drawScene() const { use(drawn_.id()); }
  void drawPicture() const { use(into_.id()); }

  void resolve() const {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, drawn_.id());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, into_.id());
    glBlitFramebuffer(0, 0, size_.x, size_.y, 0, 0, size_.x, size_.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  }

  const kit::Texture& picture() const { return picture_; }

 private:
  using Framebuffer = kit::Handle<kit::deleteFramebuffer>;
  using Memory = kit::Handle<kit::deleteRenderbuffer>;

  static Framebuffer framebuffer() {
    GLuint id = 0;
    glGenFramebuffers(1, &id);
    glBindFramebuffer(GL_FRAMEBUFFER, id);
    return Framebuffer(id);
  }
  Memory memory(GLenum format, GLenum point, int samples) const {
    GLuint id = 0;
    glGenRenderbuffers(1, &id);
    glBindRenderbuffer(GL_RENDERBUFFER, id);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, format, size_.x, size_.y);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, point, GL_RENDERBUFFER, id);
    return Memory(id);
  }
  static void check() {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
      throw kit::Error("the driver refuses the framebuffer");
  }
  void use(GLuint framebuffer) const {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, size_.x, size_.y);
  }

  glm::ivec2 size_{0};
  kit::Texture picture_;
  Framebuffer into_, drawn_;
  Memory colours_, depths_;
};

class FramebufferEffects : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"framebuffer", "effects that work on the finished picture"};
    about.view = {{4.2f, 3.4f, 7.2f}, {0, 0.9f, 0}};
    about.moment = 1.2;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(effect_, "Effect",
                    {{'0', "none"},
                     {'1', "inverted"},
                     {'2', "small blur"},
                     {'3', "medium blur"},
                     {'4', "large blur"},
                     {'5', "edges"},
                     {'6', "broken glass"}});
  }

  void load(kit::Stage& stage) override {
    solid_ = &stage.program({"solid.vert", "solid.frag"});
    colours_ = &stage.program({"fullscreen.vert", "colours.frag"});
    blur_ = &stage.program({"fullscreen.vert", "blur.frag"});
    edges_ = &stage.program({"fullscreen.vert", "edges.frag"});
    glass_ = &stage.program({"fullscreen.vert", "glass.frag"});

    kit::MeshData cube = kit::box(glm::vec3(1.5f));
    const glm::vec3 paints[6] = {{0.93f, 0.52f, 0.20f}, {0.20f, 0.60f, 0.62f}, {0.95f, 0.85f, 0.45f},
                                 {0.45f, 0.30f, 0.45f}, {0.80f, 0.28f, 0.30f}, {0.30f, 0.42f, 0.70f}};
    for (size_t i = 0; i < cube.vertices.size(); ++i) cube.vertices[i].colour = paints[i / 4];
    cube_ = kit::Mesh(cube);

    kit::MeshData floor;
    for (int z = 0; z < 8; ++z)
      for (int x = 0; x < 8; ++x)
        floor.add(kit::plane(1.5f, 1.5f), glm::vec3(float(x) * 1.5f - 5.25f, 0, float(z) * 1.5f - 5.25f),
                  (x + z) % 2 ? glm::vec3(0.82f, 0.80f, 0.74f) : glm::vec3(0.38f, 0.46f, 0.50f));
    floor_ = kit::Mesh(floor);
  }

  void step(double seconds) override { turn_ += float(seconds) * 0.6f; }

  void draw(const kit::Frame& frame) override {
    const glm::ivec2 size = frame.size();
    scene_.resizeForScene(size, frame.samples);
    half_.resize(size);

    scene_.drawScene();
    glClearColor(0.62f, 0.76f, 0.84f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    drawCubes(frame.clipFromWorld);
    scene_.resolve();

    const glm::vec2 pixel = 1.0f / glm::vec2(size);
    switch (effect_) {
      case BlurSmall: case BlurMedium: case BlurLarge: {
        // A blur of n x n pixels would read n * n values. Along the rows first and along the columns of the
        // result afterwards it reads 2 * n and gives the same picture.
        const float shares[] = {0.004f, 0.012f, 0.034f};
        const float radius = shares[effect_ - BlurSmall] * float(size.y);
        half_.drawPicture();
        blur_->set("picture", scene_.picture()).set("way", glm::vec2(pixel.x, 0)).set("radius", radius);
        kit::drawFullscreen(*blur_);
        frame.canvas.use();
        blur_->set("picture", half_.picture()).set("way", glm::vec2(0, pixel.y));
        kit::drawFullscreen(*blur_);
        break;
      }
      case Edges:
        frame.canvas.use();
        edges_->set("picture", scene_.picture()).set("pixel", pixel * std::max(1.0f, float(size.y) / 700));
        kit::drawFullscreen(*edges_);
        break;
      case BrokenGlass:
        frame.canvas.use();
        glass_->set("picture", scene_.picture()).set("wide", float(size.x) / float(size.y));
        kit::drawFullscreen(*glass_);
        break;
      default:
        frame.canvas.use();
        colours_->set("picture", scene_.picture()).set("inverted", effect_ == Inverted);
        kit::drawFullscreen(*colours_);
    }
  }

 private:
  void drawCubes(const glm::mat4& clipFromWorld) {
    auto put = [&](const kit::Mesh& mesh, const glm::mat4& worldFromModel) {
      solid_->set("clipFromModel", clipFromWorld * worldFromModel);
      mesh.draw(*solid_);
    };
    put(floor_, glm::mat4(1));
    const glm::vec3 places[] = {{-2.6f, 1.2f, -1.4f}, {0.3f, 1.3f, 0.6f}, {2.9f, 1.1f, -2.2f}, {-0.6f, 1.2f, -4.0f}};
    for (int i = 0; i < 4; ++i)
      put(cube_, glm::rotate(glm::translate(glm::mat4(1), places[i]), turn_ * (i % 2 ? 1.0f : -0.7f) + float(i),
                             glm::normalize(glm::vec3(0.2f * float(i), 1, 0.15f))));
  }

  int effect_ = Plain;
  float turn_ = 0;
  kit::Program *solid_ = nullptr, *colours_ = nullptr, *blur_ = nullptr, *edges_ = nullptr, *glass_ = nullptr;
  kit::Mesh cube_, floor_;
  Layer scene_, half_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<FramebufferEffects>(argc, argv); }
