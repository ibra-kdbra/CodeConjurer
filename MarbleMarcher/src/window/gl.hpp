// The functions of OpenGL 3.3 core that the program uses, loaded through SDL.
#pragma once

#include <SDL.h>
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>

#include <stdexcept>
#include <string>

namespace marble {

// The window or the graphics card cannot do what the program needs.
class WindowError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

#define MARBLE_GL_BASIC(X) \
    X(BindTexture) X(BlendFunc) X(Clear) X(ClearColor) X(DeleteTextures) X(Disable) X(DrawArrays) X(Enable) X(Finish) \
    X(GenTextures) X(GetError) X(GetIntegerv) X(GetString) X(PixelStorei) X(ReadPixels) X(TexImage2D) X(TexParameteri) X(Viewport)

#define MARBLE_GL_LATER(X) \
    X(ACTIVETEXTURE, ActiveTexture) X(ATTACHSHADER, AttachShader) X(BEGINQUERY, BeginQuery) X(BINDBUFFER, BindBuffer) \
    X(BINDFRAMEBUFFER, BindFramebuffer) X(BINDVERTEXARRAY, BindVertexArray) X(BUFFERDATA, BufferData) \
    X(CHECKFRAMEBUFFERSTATUS, CheckFramebufferStatus) X(COMPILESHADER, CompileShader) X(CREATEPROGRAM, CreateProgram) \
    X(CREATESHADER, CreateShader) X(DELETEBUFFERS, DeleteBuffers) X(DELETEFRAMEBUFFERS, DeleteFramebuffers) \
    X(DELETEPROGRAM, DeleteProgram) X(DELETEQUERIES, DeleteQueries) X(DELETESHADER, DeleteShader) \
    X(DELETEVERTEXARRAYS, DeleteVertexArrays) X(DRAWARRAYSINSTANCED, DrawArraysInstanced) \
    X(ENABLEVERTEXATTRIBARRAY, EnableVertexAttribArray) X(ENDQUERY, EndQuery) X(FRAMEBUFFERTEXTURE2D, FramebufferTexture2D) \
    X(GENBUFFERS, GenBuffers) X(GENFRAMEBUFFERS, GenFramebuffers) X(GENQUERIES, GenQueries) \
    X(GENVERTEXARRAYS, GenVertexArrays) X(GETPROGRAMINFOLOG, GetProgramInfoLog) X(GETPROGRAMIV, GetProgramiv) \
    X(GETQUERYOBJECTIV, GetQueryObjectiv) X(GETQUERYOBJECTUI64V, GetQueryObjectui64v) X(GETSHADERINFOLOG, GetShaderInfoLog) \
    X(GETSHADERIV, GetShaderiv) X(GETUNIFORMLOCATION, GetUniformLocation) X(LINKPROGRAM, LinkProgram) \
    X(SHADERSOURCE, ShaderSource) X(UNIFORM1F, Uniform1f) X(UNIFORM1I, Uniform1i) X(UNIFORM2F, Uniform2f) \
    X(UNIFORM3F, Uniform3f) X(UNIFORM4F, Uniform4f) X(USEPROGRAM, UseProgram) \
    X(VERTEXATTRIBDIVISOR, VertexAttribDivisor) X(VERTEXATTRIBPOINTER, VertexAttribPointer)

struct Gl {
#define X(name) decltype(&gl##name) name = nullptr;
    MARBLE_GL_BASIC(X)
#undef X
#define X(type, name) PFNGL##type##PROC name = nullptr;
    MARBLE_GL_LATER(X)
#undef X
    PFNGLGETGRAPHICSRESETSTATUSARBPROC GetGraphicsResetStatus = nullptr;  // may be missing

    // Needs a current context. Throws WindowError with the name of a missing function.
    void load();
};

// The version of the current context as a text, for messages.
std::string openGlVersion(const Gl& gl);

}  // namespace marble
