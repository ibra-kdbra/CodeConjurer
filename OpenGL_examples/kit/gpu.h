// Owners of OpenGL objects. They delete what they made and can be moved, not copied.
#pragma once
#include <array>
#include <glm/glm.hpp>
#include <string>
#include <utility>
#include <vector>

#include "kit/gl.h"
#include "kit/image.h"
#include "kit/shapes.h"

namespace kit {

class Program;

template <void (*Delete)(GLuint)>
class Handle {
 public:
  Handle() = default;
  explicit Handle(GLuint id) : id_(id) {}
  Handle(Handle&& other) noexcept : id_(std::exchange(other.id_, 0)) {}
  Handle& operator=(Handle&& other) noexcept {
    std::swap(id_, other.id_);
    return *this;
  }
  ~Handle() {
    if (id_) Delete(id_);
  }
  GLuint id() const { return id_; }
  explicit operator bool() const { return id_ != 0; }

 private:
  GLuint id_ = 0;
};

void deleteTexture(GLuint);
void deleteBuffer(GLuint);
void deleteVertexArray(GLuint);
void deleteFramebuffer(GLuint);
void deleteRenderbuffer(GLuint);
void deleteSampler(GLuint);

class Texture {
 public:
  Texture() = default;
  explicit Texture(GLenum target);  // makes the texture and binds it; the caller fills it
  void bind() const { glBindTexture(target_, handle_.id()); }
  GLuint id() const { return handle_.id(); }
  GLenum target() const { return target_; }

 private:
  Handle<deleteTexture> handle_;
  GLenum target_ = GL_TEXTURE_2D;
};

class Sampler {
 public:
  Sampler() = default;
  Sampler(GLenum minify, GLenum magnify, GLenum wrap);
  GLuint id() const { return handle_.id(); }

 private:
  Handle<deleteSampler> handle_;
};

class Buffer {
 public:
  Buffer() = default;
  explicit Buffer(GLenum target);
  template <typename T>
  void fill(const std::vector<T>& data, GLenum usage = GL_STATIC_DRAW) {
    fillBytes(data.data(), data.size() * sizeof(T), usage);
  }
  GLuint id() const { return handle_.id(); }
  void bind() const { glBindBuffer(target_, handle_.id()); }

 private:
  void fillBytes(const void* data, size_t size, GLenum usage);
  Handle<deleteBuffer> handle_;
  GLenum target_ = GL_ARRAY_BUFFER;
};

class VertexArray {
 public:
  VertexArray() = default;
  static VertexArray make();
  void bind() const { glBindVertexArray(handle_.id()); }
  GLuint id() const { return handle_.id(); }
  // `perInstance`: the value changes with the copy, not with the corner.
  void floats(const Buffer& buffer, GLuint location, int components, size_t stride, size_t offset,
              bool perInstance = false) const;

 private:
  Handle<deleteVertexArray> handle_;
};

// Triangles on the graphics card. Shader inputs: 0 position, 1 normal, 2 uv, 3 colour.
class Mesh {
 public:
  Mesh() = default;
  explicit Mesh(const MeshData& data, GLenum usage = GL_STATIC_DRAW);
  void draw(Program& program, GLenum mode = GL_TRIANGLES) const;
  void drawCopies(Program& program, int copies) const;
  const VertexArray& array() const { return array_; }
  int triangles() const { return count_ / 3; }

 private:
  VertexArray array_;
  Buffer vertices_, indices_;
  GLsizei count_ = 0;
};

// Something to draw into, followed by a change of the size when needed.
class Target {
 public:
  Target() = default;
  // Without samples colours and depth are textures, with samples they can only be resolved.
  Target(std::vector<GLenum> colourFormats, bool depth, int samples = 0);
  void resize(glm::ivec2 size);  // does nothing if the size is the same
  void use() const;              // draws go here, over the whole area
  const Texture& colour(size_t index = 0) const { return colours_[index]; }
  const Texture& depth() const { return depthTexture_; }
  GLuint id() const { return handle_.id(); }
  glm::ivec2 size() const { return size_; }

 private:
  std::vector<GLenum> formats_;
  bool hasDepth_ = false;
  int samples_ = 0;
  glm::ivec2 size_{0};
  Handle<deleteFramebuffer> handle_;
  std::vector<Texture> colours_;
  Texture depthTexture_;
  std::vector<Handle<deleteRenderbuffer>> renderbuffers_;
};

// Time that the graphics card needs between start() and stop(). The answer comes some pictures later.
class GpuTimer {
 public:
  void start();
  void stop();
  std::string text() const;  // "1.23 ms", or "-" if nothing was measured yet

 private:
  static constexpr size_t kQueries = 4;
  std::array<GLuint, kQueries> queries_{};
  std::array<bool, kQueries> open_{};
  size_t next_ = 0;
  bool running_ = false;
  double milliseconds_ = -1;

 public:
  GpuTimer() = default;
  GpuTimer(const GpuTimer&) = delete;
  GpuTimer& operator=(const GpuTimer&) = delete;
  ~GpuTimer();
};

// Draws one triangle that covers the whole picture; the vertex shader is fullscreen.vert.
void drawFullscreen(Program& program);
// Draws without any vertex data; the vertex shader makes everything from gl_VertexID and gl_InstanceID.
void drawBare(Program& program, GLenum mode, int vertices, int copies = 1);

// The picture as a texture with all mipmaps; the lower left corner of the picture is uv (0, 0).
Texture textureFrom(const Image& image);

Image readPixels(glm::ivec2 size);  // of the framebuffer that is bound for reading

bool hasExtension(const std::string& name);
void checkErrors(const std::string& where);  // throws Error if OpenGL reports one

}  // namespace kit
