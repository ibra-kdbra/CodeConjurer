#include "kit/program.h"

#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <regex>
#include <sstream>

#include "kit/error.h"

namespace kit {
namespace {

GLenum kindOf(const std::string& file) {
  const std::string ending = file.substr(file.find_last_of('.') + 1);
  if (ending == "vert") return GL_VERTEX_SHADER;
  if (ending == "tesc") return GL_TESS_CONTROL_SHADER;
  if (ending == "tese") return GL_TESS_EVALUATION_SHADER;
  if (ending == "geom") return GL_GEOMETRY_SHADER;
  if (ending == "frag") return GL_FRAGMENT_SHADER;
  throw Error(file + ": unknown kind of shader");
}

// Puts the text of `#include "name"` in its place. #line tells the compiler which file a line is from;
// OpenGL only knows numbers for files, so `names` keeps what they mean.
void expand(const std::string& file, const ShaderLoader& load, std::vector<std::string>& names, std::string& out) {
  for (const std::string& name : names)
    if (name == file) return;  // a file counts once
  const size_t number = names.size();
  names.push_back(file);
  if (number > 0) out += "#line 1 " + std::to_string(number) + "\n";
  std::istringstream in(load(file));
  int count = 0;
  for (std::string line; std::getline(in, line);) {
    ++count;
    const size_t open = line.find('"'), close = line.rfind('"');
    if (line.rfind("#include", 0) == 0 && open != std::string::npos && close > open) {
      expand(line.substr(open + 1, close - open - 1), load, names, out);
      out += "#line " + std::to_string(count + 1) + " " + std::to_string(number) + "\n";
    } else {
      out += line + "\n";
    }
  }
}

// Drivers write "0:12(5): error", "0(12) : error" or "ERROR: 0:12:". All become "file:12: ...".
std::string readable(const std::string& log, const std::vector<std::string>& names) {
  static const std::regex place(R"(^(?:ERROR: |WARNING: )?(\d+)[:(](\d+)(?:\(\d+\))?\)?\s*:\s*)");
  std::istringstream in(log);
  std::string out;
  for (std::string line; std::getline(in, line);) {
    std::smatch match;
    if (line.find_first_not_of(" \t\r\0", 0, 4) == std::string::npos) continue;
    if (std::regex_search(line, match, place) && match[1].length() < 6) {
      const size_t number = std::stoul(match[1]);
      line = (number < names.size() ? names[number] : names[0]) + ":" + match[2].str() + ": " + match.suffix().str();
    }
    out += (out.empty() ? "" : "\n") + line;
  }
  return out;
}

template <typename Get, typename Log>
std::string logOf(GLuint object, Get get, Log log) {
  GLint length = 0;
  get(object, GL_INFO_LOG_LENGTH, &length);
  std::string text(size_t(std::max(length, 1)), '\0');
  log(object, GLsizei(text.size()), nullptr, text.data());
  return text.c_str();
}

GLenum targetOf(GLenum sampler) {
  switch (sampler) {
    case GL_SAMPLER_2D: case GL_SAMPLER_2D_SHADOW: return GL_TEXTURE_2D;
    case GL_SAMPLER_3D: return GL_TEXTURE_3D;
    case GL_SAMPLER_2D_ARRAY: return GL_TEXTURE_2D_ARRAY;
    case GL_SAMPLER_CUBE: return GL_TEXTURE_CUBE_MAP;
    case GL_SAMPLER_2D_MULTISAMPLE: return GL_TEXTURE_2D_MULTISAMPLE;
    default: return 0;
  }
}

struct Shaders {  // deletes the shader objects also when an error is thrown
  std::vector<GLuint> ids;
  ~Shaders() {
    for (const GLuint id : ids) glDeleteShader(id);
  }
};

}  // namespace

Program::Program(std::vector<std::string> files, const ShaderLoader& load, std::vector<std::string> feedback)
    : files_(std::move(files)), feedback_(std::move(feedback)) {
  id_ = build(load);
  inspect();
}

Program::~Program() { glDeleteProgram(id_); }

std::string Program::title() const {
  std::string text;
  for (const std::string& file : files_) text += (text.empty() ? "" : " + ") + file;
  return text;
}

GLuint Program::build(const ShaderLoader& load) const {
  Shaders shaders;
  for (const std::string& file : files_) {
    std::vector<std::string> names;
    std::string text;
    expand(file, load, names, text);
    const GLuint shader = glCreateShader(kindOf(file));
    shaders.ids.push_back(shader);
    const char* pointer = text.c_str();
    glShaderSource(shader, 1, &pointer, nullptr);
    glCompileShader(shader);
    GLint good = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
    if (!good) throw Error("shader error\n" + readable(logOf(shader, glGetShaderiv, glGetShaderInfoLog), names));
  }
  const GLuint id = glCreateProgram();
  for (const GLuint shader : shaders.ids) glAttachShader(id, shader);
  if (!feedback_.empty()) {
    std::vector<const char*> names;
    for (const std::string& name : feedback_) names.push_back(name.c_str());
    glTransformFeedbackVaryings(id, GLsizei(names.size()), names.data(), GL_INTERLEAVED_ATTRIBS);
  }
  glLinkProgram(id);
  for (const GLuint shader : shaders.ids) glDetachShader(id, shader);
  GLint good = 0;
  glGetProgramiv(id, GL_LINK_STATUS, &good);
  if (!good) {
    const std::string log = logOf(id, glGetProgramiv, glGetProgramInfoLog);
    glDeleteProgram(id);
    throw Error("shader error\n" + title() + ": " + log);
  }
  return id;
}

void Program::inspect() {
  glUseProgram(id_);
  GLint count = 0;
  glGetProgramiv(id_, GL_ACTIVE_UNIFORMS, &count);
  int units = 0;
  char name[256];
  for (GLint i = 0; i < count; ++i) {
    Value value;
    glGetActiveUniform(id_, GLuint(i), sizeof name, nullptr, &value.count, &value.type, name);
    value.location = glGetUniformLocation(id_, name);
    if (value.location < 0) continue;  // built in
    std::string plain = name;
    if (const size_t end = plain.rfind("[0]"); end != std::string::npos && end + 3 == plain.size()) plain.resize(end);
    if (targetOf(value.type)) {
      value.unit = units++;
      glUniform1i(value.location, value.unit);
    }
    values_[plain] = std::move(value);
  }
  glGetProgramiv(id_, GL_ACTIVE_ATTRIBUTES, &count);
  for (GLint i = 0; i < count; ++i) {
    GLint size = 0;
    GLenum type = 0;
    glGetActiveAttrib(id_, GLuint(i), sizeof name, nullptr, &size, &type, name);
    const GLint location = glGetAttribLocation(id_, name);
    if (location >= 0) inputs_[name] = location;
  }
}

void Program::reload(const ShaderLoader& load) {
  Program fresh(files_, load, feedback_);  // if this throws, nothing has changed
  for (auto& [name, value] : fresh.values_) {
    const auto old = values_.find(name);
    if (old == values_.end() || old->second.type != value.type || old->second.count != value.count)
      throw Error(title() + ": the example does not supply the value '" + name + "' in this form");
    value.bytes = old->second.bytes;
    value.texture = old->second.texture;
    value.sampler = old->second.sampler;
    value.target = old->second.target;
  }
  for (const auto& [name, location] : fresh.inputs_)
    if (!inputs_.count(name)) throw Error(title() + ": the example does not supply the input '" + name + "'");
  // The example goes on to set values that the changed shaders no longer use. They may come back later.
  for (const auto& [name, value] : values_) {
    if (fresh.values_.count(name)) continue;
    Value& unused = fresh.values_[name] = value;
    unused.location = unused.unit = -1;
  }
  std::swap(id_, fresh.id_);
  values_ = std::move(fresh.values_);
  inputs_ = std::move(fresh.inputs_);
  checked_.clear();
  glUseProgram(id_);
  for (const auto& [name, value] : values_)
    if (!value.bytes.empty()) upload(value);
}

Program::Value& Program::find(const std::string& name) {
  const auto found = values_.find(name);
  if (found == values_.end()) throw Error(title() + ": no shader uses a value '" + name + "'");
  return found->second;
}

void Program::store(const std::string& name, GLenum type, const void* data, size_t bytes, int count) {
  Value& value = find(name);
  const bool truth = type == GL_INT && value.type == GL_BOOL;
  if (value.type != type && !truth) throw Error(title() + ": the value '" + name + "' has another type in the shader");
  if (value.count != count)
    throw Error(title() + ": '" + name + "' needs " + std::to_string(value.count) + " values, not " +
                std::to_string(count));
  const uint8_t* first = static_cast<const uint8_t*>(data);
  if (value.bytes.size() == bytes && std::memcmp(value.bytes.data(), first, bytes) == 0) return;
  value.bytes.assign(first, first + bytes);
  glUseProgram(id_);
  upload(value);
}

void Program::upload(const Value& value) const {
  if (value.location < 0) return;
  const GLfloat* f = reinterpret_cast<const GLfloat*>(value.bytes.data());
  const GLint* i = reinterpret_cast<const GLint*>(value.bytes.data());
  switch (value.type) {
    case GL_FLOAT: glUniform1fv(value.location, value.count, f); break;
    case GL_FLOAT_VEC2: glUniform2fv(value.location, value.count, f); break;
    case GL_FLOAT_VEC3: glUniform3fv(value.location, value.count, f); break;
    case GL_FLOAT_VEC4: glUniform4fv(value.location, value.count, f); break;
    case GL_FLOAT_MAT3: glUniformMatrix3fv(value.location, value.count, GL_FALSE, f); break;
    case GL_FLOAT_MAT4: glUniformMatrix4fv(value.location, value.count, GL_FALSE, f); break;
    default: glUniform1iv(value.location, value.count, i); break;
  }
}

Program& Program::set(const std::string& name, float value) {
  store(name, GL_FLOAT, &value, sizeof value, 1);
  return *this;
}
Program& Program::set(const std::string& name, int value) {
  store(name, GL_INT, &value, sizeof value, 1);
  return *this;
}
Program& Program::set(const std::string& name, bool value) { return set(name, value ? 1 : 0); }
Program& Program::set(const std::string& name, const glm::vec2& value) {
  store(name, GL_FLOAT_VEC2, glm::value_ptr(value), sizeof value, 1);
  return *this;
}
Program& Program::set(const std::string& name, const glm::vec3& value) {
  store(name, GL_FLOAT_VEC3, glm::value_ptr(value), sizeof value, 1);
  return *this;
}
Program& Program::set(const std::string& name, const glm::vec4& value) {
  store(name, GL_FLOAT_VEC4, glm::value_ptr(value), sizeof value, 1);
  return *this;
}
Program& Program::set(const std::string& name, const glm::mat3& value) {
  store(name, GL_FLOAT_MAT3, glm::value_ptr(value), sizeof value, 1);
  return *this;
}
Program& Program::set(const std::string& name, const glm::mat4& value) {
  store(name, GL_FLOAT_MAT4, glm::value_ptr(value), sizeof value, 1);
  return *this;
}
Program& Program::set(const std::string& name, const std::vector<glm::vec3>& values) {
  store(name, GL_FLOAT_VEC3, values.data(), values.size() * sizeof values[0], int(values.size()));
  return *this;
}
Program& Program::set(const std::string& name, const std::vector<glm::vec4>& values) {
  store(name, GL_FLOAT_VEC4, values.data(), values.size() * sizeof values[0], int(values.size()));
  return *this;
}

Program& Program::set(const std::string& name, const Texture& texture, const Sampler* sampler) {
  Value& value = find(name);
  if (targetOf(value.type) != texture.target())
    throw Error(title() + ": '" + name + "' has another type in the shader than the texture");
  value.texture = texture.id();
  value.sampler = sampler ? sampler->id() : 0;
  value.target = texture.target();
  return *this;
}

void Program::prepare() {
  glUseProgram(id_);
  for (const auto& [name, value] : values_) {
    if (value.unit < 0) continue;
    glActiveTexture(GL_TEXTURE0 + GLenum(value.unit));
    glBindTexture(value.target ? value.target : GL_TEXTURE_2D, value.texture);
    glBindSampler(GLuint(value.unit), value.sampler);
  }
  glActiveTexture(GL_TEXTURE0);

  GLint array = 0;
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &array);
  if (!checked_.insert(GLuint(array)).second) return;
  for (const auto& [name, value] : values_)
    if (value.unit >= 0 ? value.texture == 0 : value.location >= 0 && value.bytes.empty())
      throw Error(title() + ": the value '" + name + "' was never set");
  for (const auto& [name, location] : inputs_) {
    GLint enabled = 0;
    glGetVertexAttribiv(GLuint(location), GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
    if (!enabled) throw Error(title() + ": the mesh has no data for the input '" + name + "'");
  }
}

}  // namespace kit
