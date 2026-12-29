// Shader files that are compiled into the programs, so that no program looks for files at run time.
#pragma once
#include <string>
#include <vector>

namespace kit {

struct ShaderSource {
  const char* name;
  const char* text;
};

const std::vector<ShaderSource>& exampleShaders();  // shaders/ of the example
const std::vector<ShaderSource>& sharedShaders();   // kit/glsl/

}  // namespace kit
