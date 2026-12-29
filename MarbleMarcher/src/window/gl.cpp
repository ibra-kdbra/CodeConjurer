#include "window/gl.hpp"

namespace marble {

void Gl::load() {
    const auto find = [](const char* name) {
        void* address = SDL_GL_GetProcAddress(name);
        if (address == nullptr) {
            throw WindowError(std::string("the graphics driver has no function ") + name);
        }
        return address;
    };
#define X(name) name = reinterpret_cast<decltype(name)>(find("gl" #name));
    MARBLE_GL_BASIC(X)
#undef X
#define X(type, name) name = reinterpret_cast<decltype(name)>(find("gl" #name));
    MARBLE_GL_LATER(X)
#undef X
    if (SDL_GL_ExtensionSupported("GL_ARB_robustness") == SDL_TRUE) {
        GetGraphicsResetStatus = reinterpret_cast<decltype(GetGraphicsResetStatus)>(SDL_GL_GetProcAddress("glGetGraphicsResetStatusARB"));
    }
}

std::string openGlVersion(const Gl& gl) {
    const GLubyte* text = gl.GetString != nullptr ? gl.GetString(GL_VERSION) : nullptr;
    return text != nullptr ? reinterpret_cast<const char*>(text) : "unknown";
}

}  // namespace marble
