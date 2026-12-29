// The functions of OpenGL 3.3 that the program uses, fetched from the driver at run time.
#pragma once

#include <string>

#define GLFW_INCLUDE_GLCOREARB
#include <GLFW/glfw3.h>

#define CHESS3D_GL_FUNCTIONS(X)                              \
    X(PFNGLACTIVETEXTUREPROC, ActiveTexture)                 \
    X(PFNGLATTACHSHADERPROC, AttachShader)                   \
    X(PFNGLBINDBUFFERPROC, BindBuffer)                       \
    X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer)             \
    X(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer)           \
    X(PFNGLBINDTEXTUREPROC, BindTexture)                     \
    X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray)             \
    X(PFNGLBLENDFUNCPROC, BlendFunc)                         \
    X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer)             \
    X(PFNGLBUFFERDATAPROC, BufferData)                       \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) \
    X(PFNGLCLEARPROC, Clear)                                 \
    X(PFNGLCLEARCOLORPROC, ClearColor)                       \
    X(PFNGLCOLORMASKPROC, ColorMask)                         \
    X(PFNGLCOMPILESHADERPROC, CompileShader)                 \
    X(PFNGLCREATEPROGRAMPROC, CreateProgram)                 \
    X(PFNGLCREATESHADERPROC, CreateShader)                   \
    X(PFNGLCULLFACEPROC, CullFace)                           \
    X(PFNGLDELETEBUFFERSPROC, DeleteBuffers)                 \
    X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers)       \
    X(PFNGLDELETEPROGRAMPROC, DeleteProgram)                 \
    X(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers)     \
    X(PFNGLDELETESHADERPROC, DeleteShader)                   \
    X(PFNGLDELETETEXTURESPROC, DeleteTextures)               \
    X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays)       \
    X(PFNGLDEPTHMASKPROC, DepthMask)                         \
    X(PFNGLDISABLEPROC, Disable)                             \
    X(PFNGLDRAWARRAYSPROC, DrawArrays)                       \
    X(PFNGLDRAWARRAYSINSTANCEDPROC, DrawArraysInstanced)     \
    X(PFNGLDRAWBUFFERPROC, DrawBuffer)                       \
    X(PFNGLDRAWELEMENTSPROC, DrawElements)                   \
    X(PFNGLENABLEPROC, Enable)                               \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D)   \
    X(PFNGLGENBUFFERSPROC, GenBuffers)                       \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers)             \
    X(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers)           \
    X(PFNGLGENTEXTURESPROC, GenTextures)                     \
    X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays)             \
    X(PFNGLGETERRORPROC, GetError)                           \
    X(PFNGLGETINTEGERVPROC, GetIntegerv)                     \
    X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog)         \
    X(PFNGLGETPROGRAMIVPROC, GetProgramiv)                   \
    X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog)           \
    X(PFNGLGETSHADERIVPROC, GetShaderiv)                     \
    X(PFNGLGETSTRINGPROC, GetString)                         \
    X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation)       \
    X(PFNGLLINKPROGRAMPROC, LinkProgram)                     \
    X(PFNGLPIXELSTOREIPROC, PixelStorei)                     \
    X(PFNGLREADBUFFERPROC, ReadBuffer)                       \
    X(PFNGLREADPIXELSPROC, ReadPixels)                       \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) \
    X(PFNGLSCISSORPROC, Scissor)                             \
    X(PFNGLSHADERSOURCEPROC, ShaderSource)                   \
    X(PFNGLSTENCILFUNCPROC, StencilFunc)                     \
    X(PFNGLSTENCILOPPROC, StencilOp)                         \
    X(PFNGLTEXIMAGE2DPROC, TexImage2D)                       \
    X(PFNGLTEXPARAMETERIPROC, TexParameteri)                 \
    X(PFNGLUNIFORM1FPROC, Uniform1f)                         \
    X(PFNGLUNIFORM1IPROC, Uniform1i)                         \
    X(PFNGLUNIFORM2FPROC, Uniform2f)                         \
    X(PFNGLUNIFORM3FPROC, Uniform3f)                         \
    X(PFNGLUNIFORM4FPROC, Uniform4f)                         \
    X(PFNGLUNIFORMMATRIX4FVPROC, UniformMatrix4fv)           \
    X(PFNGLUSEPROGRAMPROC, UseProgram)                       \
    X(PFNGLVERTEXATTRIBDIVISORPROC, VertexAttribDivisor)     \
    X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer)     \
    X(PFNGLVIEWPORTPROC, Viewport)

namespace window {

struct Gl {
#define CHESS3D_DECLARE(type, name) type name = nullptr;
    CHESS3D_GL_FUNCTIONS(CHESS3D_DECLARE)
#undef CHESS3D_DECLARE

    /// Looks up all functions in the current context. Empty on success, otherwise the name of the first one that is missing.
    std::string load();
};

}  // namespace window
