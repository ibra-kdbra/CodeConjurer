// A linked set of shaders with checks: a value that the shaders do not know, a value of the wrong type,
// and a value or an input that nobody supplied are errors, not a black picture.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "kit/gpu.h"

namespace kit {

// Finds the text of a shader file by its name.
using ShaderLoader = std::function<std::string(const std::string& name)>;

class Program {
 public:
  // The kind of each shader follows from the ending: .vert .tesc .tese .geom .frag.
  // `feedback` names outputs of the last stage before the rasteriser to be written into a buffer.
  Program(std::vector<std::string> files, const ShaderLoader& load, std::vector<std::string> feedback = {});
  ~Program();
  Program(const Program&) = delete;
  Program& operator=(const Program&) = delete;

  // Builds the program again and keeps all values. If this fails, or if the shaders need a value that was
  // not there before, the old program stays and Error is thrown.
  void reload(const ShaderLoader& load);

  Program& set(const std::string& name, float value);
  Program& set(const std::string& name, int value);
  Program& set(const std::string& name, bool value);
  Program& set(const std::string& name, const glm::vec2& value);
  Program& set(const std::string& name, const glm::vec3& value);
  Program& set(const std::string& name, const glm::vec4& value);
  Program& set(const std::string& name, const glm::mat3& value);
  Program& set(const std::string& name, const glm::mat4& value);
  Program& set(const std::string& name, const std::vector<glm::vec3>& values);
  Program& set(const std::string& name, const std::vector<glm::vec4>& values);
  // Every sampler has its own texture unit, chosen by the program.
  Program& set(const std::string& name, const Texture& texture, const Sampler* sampler = nullptr);

  // Makes this the active program for the next draw call and checks that nothing is missing for the
  // vertex array that is bound.
  void prepare();
  GLuint id() const { return id_; }

 private:
  struct Value {
    GLint location = -1;  // -1: the shaders do not use it since the last reload
    GLenum type = 0;
    GLint count = 0;
    std::vector<uint8_t> bytes;  // empty until the value is set
    int unit = -1;               // of a sampler
    GLuint texture = 0, sampler = 0;
    GLenum target = 0;
  };

  GLuint build(const ShaderLoader& load) const;
  void inspect();
  Value& find(const std::string& name);
  void store(const std::string& name, GLenum type, const void* data, size_t bytes, int count);
  void upload(const Value& value) const;
  std::string title() const;

  std::vector<std::string> files_, feedback_;
  GLuint id_ = 0;
  std::map<std::string, Value> values_;
  std::map<std::string, GLint> inputs_;
  std::set<GLuint> checked_;  // vertex arrays that supply all inputs
};

}  // namespace kit
