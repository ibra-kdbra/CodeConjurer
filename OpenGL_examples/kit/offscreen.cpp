#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <cstring>

#include "kit/context.h"
#include "kit/error.h"
#include "kit/gl.h"

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

namespace kit {
namespace {

bool contains(const char* list, const char* word) { return list && std::strstr(list, word); }

// Mesa needs no device for its surfaceless platform; other drivers list their cards as devices.
std::vector<EGLDisplay> candidates() {
  std::vector<EGLDisplay> displays;
  const char* extensions = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
  if (contains(extensions, "EGL_MESA_platform_surfaceless"))
    displays.push_back(eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr));
  if (contains(extensions, "EGL_EXT_platform_device")) {
    const auto query = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC>(eglGetProcAddress("eglQueryDevicesEXT"));
    EGLDeviceEXT devices[16];
    EGLint count = 0;
    if (query && query(16, devices, &count))
      for (EGLint i = 0; i < count; ++i)
        displays.push_back(eglGetPlatformDisplay(EGL_PLATFORM_DEVICE_EXT, devices[i], nullptr));
  }
  return displays;
}

EGLContext contextOf(EGLDisplay display, int major, int minor, bool debug) {
  const EGLint wanted[] = {EGL_SURFACE_TYPE, 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
  EGLConfig config = nullptr;
  EGLint count = 0;
  if (!eglChooseConfig(display, wanted, &config, 1, &count) || count == 0) return EGL_NO_CONTEXT;
  const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION, major,
                               EGL_CONTEXT_MINOR_VERSION, minor,
                               EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                               EGL_CONTEXT_OPENGL_DEBUG, debug ? EGL_TRUE : EGL_FALSE,
                               EGL_NONE};
  return eglCreateContext(display, config, EGL_NO_CONTEXT, attributes);
}

}  // namespace

Offscreen::Offscreen(const ContextWish& wish) {
  std::string offered;
  for (const EGLDisplay display : candidates()) {
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) continue;
    if (contains(eglQueryString(display, EGL_EXTENSIONS), "EGL_KHR_surfaceless_context") && eglBindAPI(EGL_OPENGL_API)) {
      const EGLContext context = contextOf(display, wish.major, wish.minor, wish.debug);
      if (context != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
        display_ = display;
        context_ = context;
        return;
      }
      if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
      // Ask what there is, for the message.
      const EGLContext any = contextOf(display, 1, 0, false);
      if (any != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, any)) {
        const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        if (version && offered.empty()) offered = version;
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
      }
      if (any != EGL_NO_CONTEXT) eglDestroyContext(display, any);
    }
    eglTerminate(display);
  }
  if (!offered.empty()) throw Error(needsVersion(wish, offered));
  throw Error("this system cannot draw without a display (no surfaceless EGL context); install libegl-mesa0");
}

Offscreen::~Offscreen() {
  eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(display_, context_);
  eglTerminate(display_);
}

std::string needsVersion(const ContextWish& wish, const std::string& offered) {
  return "needs OpenGL " + std::to_string(wish.major) + "." + std::to_string(wish.minor) + ", this driver offers " +
         offered.substr(0, offered.find(' '));
}

}  // namespace kit
