#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <cstdlib>
#include <cstring>
#include <format>
#include <vector>
#include "opengl/api.h"
#include "renderer/backend.h"

namespace axy::render::opengl {
#define X(n) decltype(&::n) n = nullptr;
AXY_GL_FUNCTIONS(X)
#undef X

bool debug_wanted() { const char* v = std::getenv("AXY_GL_DEBUG"); return v && *v && std::strcmp(v, "0") != 0; }

namespace {
template <class Get> bool load(Get&& get, std::string& error) {
#define X(n) n = reinterpret_cast<decltype(n)>(get(#n)); if (!n) { error = "the driver has no " #n; return false; }
    AXY_GL_FUNCTIONS(X)
#undef X
    int major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major * 10 + minor < 45) { error = std::format("OpenGL {}.{} is older than 4.5", major, minor); return false; }
    return true;
}

class WindowContext final : public Context {
public:
    ~WindowContext() override { left(); if (context_) SDL_GL_DestroyContext(context_); }
    bool open(SDL_Window* window, std::string& error) {
        window_ = window;
        context_ = SDL_GL_CreateContext(window);
        if (!context_) { error = SDL_GetError(); return false; }
        activate();
        return load([](const char* n) { return SDL_GL_GetProcAddress(n); }, error);
    }

protected:
    void enter() override { SDL_GL_MakeCurrent(window_, context_); }
    void leave() override { SDL_GL_MakeCurrent(nullptr, nullptr); }

private:
    SDL_Window* window_ = nullptr;
    SDL_GLContext context_ = nullptr;
};

#define AXY_EGL_FUNCTIONS(X) X(eglGetProcAddress) X(eglQueryString) X(eglInitialize) X(eglBindAPI) X(eglChooseConfig) X(eglCreateContext) X(eglDestroyContext) X(eglMakeCurrent)
struct Egl {
#define X(n) decltype(&::n) n = nullptr;
    AXY_EGL_FUNCTIONS(X)
#undef X
    PFNEGLGETPLATFORMDISPLAYEXTPROC display = nullptr;
    PFNEGLQUERYDEVICESEXTPROC devices = nullptr;
    PFNEGLQUERYDEVICESTRINGEXTPROC device_string = nullptr;
    bool ok = false;
    Egl() {
        void* library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
#define X(n) n = reinterpret_cast<decltype(n)>(dlsym(library, #n)); if (!n) return;
        AXY_EGL_FUNCTIONS(X)
#undef X
        display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
        devices = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC>(eglGetProcAddress("eglQueryDevicesEXT"));
        device_string = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(eglGetProcAddress("eglQueryDeviceStringEXT"));
        ok = display != nullptr;
    }
};
bool has(const char* list, std::string_view name) { return list && std::format(" {} ", list).contains(std::format(" {} ", name)); }

// Displays stay initialised for the life of the process: EGL counts neither users nor initialisations.
class SurfacelessContext final : public Context {
public:
    ~SurfacelessContext() override { left(); if (context_) egl().eglDestroyContext(display_, context_); }
    bool open(std::string& error) {
        const Egl& e = egl();
        if (!e.ok) { error = "libEGL.so.1 offers no platform displays"; return false; }
        error = "no EGL display without a surface has OpenGL 4.5";
        if (e.devices && e.device_string) { // hardware first
            EGLint count = 0;
            e.devices(0, nullptr, &count);
            std::vector<EGLDeviceEXT> all(size_t(std::max(count, 0)));
            e.devices(count, all.data(), &count);
            for (const bool software : {false, true}) for (const EGLDeviceEXT d : all)
                if (has(e.device_string(d, EGL_EXTENSIONS), "EGL_MESA_device_software") == software && try_display(e.display(EGL_PLATFORM_DEVICE_EXT, d, nullptr), error)) return true;
        }
        return try_display(e.display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr), error);
    }

protected:
    void enter() override { egl().eglBindAPI(EGL_OPENGL_API); egl().eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, context_); }
    void leave() override { egl().eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); }

private:
    static const Egl& egl() { static const Egl e; return e; }
    bool try_display(EGLDisplay display, std::string& error) {
        const Egl& e = egl();
        if (display == EGL_NO_DISPLAY || !e.eglInitialize(display, nullptr, nullptr)) return false;
        const char* extensions = e.eglQueryString(display, EGL_EXTENSIONS);
        if (!has(extensions, "EGL_KHR_surfaceless_context") || !e.eglBindAPI(EGL_OPENGL_API)) return false;
        EGLConfig config = EGL_NO_CONFIG_KHR;
        if (!has(extensions, "EGL_KHR_no_config_context")) {
            const EGLint wanted[] = {EGL_SURFACE_TYPE, EGL_DONT_CARE, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
            EGLint found = 0;
            if (!e.eglChooseConfig(display, wanted, &config, 1, &found) || !found) return false;
        }
        const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                                     EGL_CONTEXT_OPENGL_DEBUG, debug_wanted() ? EGL_TRUE : EGL_FALSE, EGL_NONE};
        const EGLContext made = e.eglCreateContext(display, config, EGL_NO_CONTEXT, attributes);
        if (made == EGL_NO_CONTEXT) return false;
        display_ = display;
        context_ = made;
        activate();
        if (load([&](const char* n) { return e.eglGetProcAddress(n); }, error)) return true;
        left();
        e.eglDestroyContext(display, context_);
        context_ = EGL_NO_CONTEXT;
        return false;
    }
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
};
} // namespace

std::unique_ptr<Context> Context::create(SDL_Window* window, std::string& error) {
    if (window) {
        auto c = std::make_unique<WindowContext>();
        if (c->open(window, error)) return c;
    } else {
        auto c = std::make_unique<SurfacelessContext>();
        if (c->open(error)) return c;
    }
    return nullptr;
}
} // namespace axy::render::opengl

namespace axy::render {
void set_opengl_attributes() {
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 5);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    if (opengl::debug_wanted()) SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_DEBUG_FLAG);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8); SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8); SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);  // depth lives in the renderer's own images
}
} // namespace axy::render
