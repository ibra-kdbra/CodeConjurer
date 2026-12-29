#include "kit/gpu.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "kit/error.h"
#include "kit/program.h"

namespace kit {

void deleteTexture(GLuint id) { glDeleteTextures(1, &id); }
void deleteBuffer(GLuint id) { glDeleteBuffers(1, &id); }
void deleteVertexArray(GLuint id) { glDeleteVertexArrays(1, &id); }
void deleteFramebuffer(GLuint id) { glDeleteFramebuffers(1, &id); }
void deleteRenderbuffer(GLuint id) { glDeleteRenderbuffers(1, &id); }
void deleteSampler(GLuint id) { glDeleteSamplers(1, &id); }

namespace {

template <typename Generate>
GLuint make(Generate generate) {
  GLuint id = 0;
  generate(1, &id);
  return id;
}

bool isDepth(GLenum format) { return format == GL_DEPTH_COMPONENT24 || format == GL_DEPTH_COMPONENT32F; }

Texture emptyTexture(GLenum format, glm::ivec2 size) {
  Texture texture(GL_TEXTURE_2D);
  const GLenum layout = isDepth(format) ? GL_DEPTH_COMPONENT : GL_RGBA;
  glTexImage2D(GL_TEXTURE_2D, 0, GLint(format), size.x, size.y, 0, layout, GL_FLOAT, nullptr);
  const GLint filter = isDepth(format) ? GL_NEAREST : GL_LINEAR;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return texture;
}

}  // namespace

Texture::Texture(GLenum target) : handle_(make(glGenTextures)), target_(target) { bind(); }

Sampler::Sampler(GLenum minify, GLenum magnify, GLenum wrap) : handle_(make(glGenSamplers)) {
  glSamplerParameteri(id(), GL_TEXTURE_MIN_FILTER, GLint(minify));
  glSamplerParameteri(id(), GL_TEXTURE_MAG_FILTER, GLint(magnify));
  glSamplerParameteri(id(), GL_TEXTURE_WRAP_S, GLint(wrap));
  glSamplerParameteri(id(), GL_TEXTURE_WRAP_T, GLint(wrap));
}

Buffer::Buffer(GLenum target) : handle_(make(glGenBuffers)), target_(target) { bind(); }

void Buffer::fillBytes(const void* data, size_t size, GLenum usage) {
  bind();
  glBufferData(target_, GLsizeiptr(size), data, usage);
}

VertexArray VertexArray::make() {
  VertexArray array;
  array.handle_ = Handle<deleteVertexArray>(kit::make(glGenVertexArrays));
  array.bind();
  return array;
}

void VertexArray::floats(const Buffer& buffer, GLuint location, int components, size_t stride, size_t offset,
                         bool perInstance) const {
  bind();
  buffer.bind();
  glEnableVertexAttribArray(location);
  glVertexAttribPointer(location, components, GL_FLOAT, GL_FALSE, GLsizei(stride),
                        reinterpret_cast<const void*>(offset));
  glVertexAttribDivisor(location, perInstance ? 1 : 0);
}

Mesh::Mesh(const MeshData& data, GLenum usage)
    : array_(VertexArray::make()),
      vertices_(GL_ARRAY_BUFFER),
      indices_(GL_ELEMENT_ARRAY_BUFFER),  // the vertex array remembers this one
      count_(GLsizei(data.indices.size())) {
  vertices_.fill(data.vertices, usage);
  indices_.fill(data.indices, usage);
  array_.floats(vertices_, 0, 3, sizeof(Vertex), offsetof(Vertex, position));
  array_.floats(vertices_, 1, 3, sizeof(Vertex), offsetof(Vertex, normal));
  array_.floats(vertices_, 2, 2, sizeof(Vertex), offsetof(Vertex, uv));
  array_.floats(vertices_, 3, 3, sizeof(Vertex), offsetof(Vertex, colour));
  glBindVertexArray(0);
}

void Mesh::draw(Program& program, GLenum mode) const {
  array_.bind();
  program.prepare();
  glDrawElements(mode, count_, GL_UNSIGNED_INT, nullptr);
}

void Mesh::drawCopies(Program& program, int copies) const {
  array_.bind();
  program.prepare();
  glDrawElementsInstanced(GL_TRIANGLES, count_, GL_UNSIGNED_INT, nullptr, copies);
}

Target::Target(std::vector<GLenum> colourFormats, bool depth, int samples)
    : formats_(std::move(colourFormats)), hasDepth_(depth), samples_(samples) {}

void Target::resize(glm::ivec2 size) {
  if (size == size_ && handle_) return;
  // Release the old memory first; both together may be too much for the card.
  colours_.clear();
  renderbuffers_.clear();
  depthTexture_ = Texture();
  handle_ = Handle<deleteFramebuffer>(make(glGenFramebuffers));
  glBindFramebuffer(GL_FRAMEBUFFER, handle_.id());
  auto attach = [&](GLenum format, GLenum point) {
    if (samples_ > 0) {
      renderbuffers_.emplace_back(make(glGenRenderbuffers));
      glBindRenderbuffer(GL_RENDERBUFFER, renderbuffers_.back().id());
      glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, format, size.x, size.y);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, point, GL_RENDERBUFFER, renderbuffers_.back().id());
      return Texture();
    }
    Texture texture = emptyTexture(format, size);
    glFramebufferTexture2D(GL_FRAMEBUFFER, point, GL_TEXTURE_2D, texture.id(), 0);
    return texture;
  };
  std::vector<GLenum> points;
  for (const GLenum format : formats_) {
    points.push_back(GL_COLOR_ATTACHMENT0 + GLenum(points.size()));
    colours_.push_back(attach(format, points.back()));
  }
  if (hasDepth_) depthTexture_ = attach(GL_DEPTH_COMPONENT24, GL_DEPTH_ATTACHMENT);
  if (points.empty()) {
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
  } else {
    glDrawBuffers(GLsizei(points.size()), points.data());
  }
  const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (status != GL_FRAMEBUFFER_COMPLETE || glGetError() == GL_OUT_OF_MEMORY)
    throw Error("the driver cannot draw into a picture of " + std::to_string(size.x) + "x" + std::to_string(size.y) +
                " with " + std::to_string(samples_) + " samples; try a smaller --size or --samples");
  size_ = size;
}

void Target::use() const {
  glBindFramebuffer(GL_FRAMEBUFFER, handle_.id());
  glViewport(0, 0, size_.x, size_.y);
}

void GpuTimer::start() {
  if (!queries_[0]) glGenQueries(GLsizei(kQueries), queries_.data());
  // Fetch every answer that is ready, and never wait for one.
  for (size_t i = 0; i < kQueries; ++i) {
    GLint ready = 0;
    if (open_[i]) glGetQueryObjectiv(queries_[i], GL_QUERY_RESULT_AVAILABLE, &ready);
    if (!ready) continue;
    GLuint64 nanoseconds = 0;
    glGetQueryObjectui64v(queries_[i], GL_QUERY_RESULT, &nanoseconds);
    open_[i] = false;
    const double value = double(nanoseconds) * 1e-6;
    milliseconds_ = milliseconds_ < 0 ? value : milliseconds_ * 0.9 + value * 0.1;
  }
  running_ = !open_[next_];
  if (running_) glBeginQuery(GL_TIME_ELAPSED, queries_[next_]);
}

void GpuTimer::stop() {
  if (!running_) return;
  glEndQuery(GL_TIME_ELAPSED);
  open_[next_] = true;
  next_ = (next_ + 1) % kQueries;
  running_ = false;
}

std::string GpuTimer::text() const {
  if (milliseconds_ < 0) return "-";
  char text[32];
  std::snprintf(text, sizeof text, "%.2f ms", milliseconds_);
  return text;
}

GpuTimer::~GpuTimer() {
  if (queries_[0]) glDeleteQueries(GLsizei(kQueries), queries_.data());
}

void drawFullscreen(Program& program) {
  glDisable(GL_DEPTH_TEST);
  drawBare(program, GL_TRIANGLES, 3);
  glEnable(GL_DEPTH_TEST);
}

void drawBare(Program& program, GLenum mode, int vertices, int copies) {
  // The core profile wants a vertex array even if it is empty.
  const VertexArray empty = VertexArray::make();
  program.prepare();
  glDrawArraysInstanced(mode, 0, vertices, copies);
  glBindVertexArray(0);
}

Texture textureFrom(const Image& image) {
  GLint most = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
  if (image.width > most || image.height > most)
    throw Error("a picture of " + std::to_string(image.width) + "x" + std::to_string(image.height) +
                " is too large for this graphics card, which takes " + std::to_string(most) + "x" +
                std::to_string(most));
  Texture texture(GL_TEXTURE_2D);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
               flipped(image).rgba.data());
  glGenerateMipmap(GL_TEXTURE_2D);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  return texture;
}

Image readPixels(glm::ivec2 size) {
  Image image(size.x, size.y);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, size.x, size.y, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
  for (size_t i = 3; i < image.rgba.size(); i += 4) image.rgba[i] = 255;
  return flipped(image);
}

bool hasExtension(const std::string& name) {
  GLint count = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &count);
  for (GLint i = 0; i < count; ++i)
    if (name == reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)))) return true;
  return false;
}

void checkErrors(const std::string& where) {
  const GLenum error = glGetError();
  if (error == GL_NO_ERROR) return;
  while (glGetError() != GL_NO_ERROR) {
  }
  const char* name = error == GL_INVALID_ENUM                    ? "invalid enum"
                     : error == GL_INVALID_VALUE                 ? "invalid value"
                     : error == GL_INVALID_OPERATION             ? "invalid operation"
                     : error == GL_INVALID_FRAMEBUFFER_OPERATION ? "invalid framebuffer operation"
                     : error == GL_OUT_OF_MEMORY                 ? "out of memory"
                                                                 : "unknown error";
  throw Error("OpenGL reports '" + std::string(name) + "' " + where);
}

}  // namespace kit
