#include "gl.hpp"

namespace window {

std::string Gl::load() {
#define CHESS3D_LOAD(type, name)                                      \
    name = reinterpret_cast<type>(glfwGetProcAddress("gl" #name));    \
    if (!name) return "gl" #name;
    CHESS3D_GL_FUNCTIONS(CHESS3D_LOAD)
#undef CHESS3D_LOAD
    return "";
}

}  // namespace window
