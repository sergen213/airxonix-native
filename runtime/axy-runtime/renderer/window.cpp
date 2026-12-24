#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <format>
#include "core/log.h"
#include "renderer/backend.h"

namespace axy::render {
namespace {
SDL_DisplayID display_at(int index) {
    int count = 0;
    SDL_DisplayID* list = SDL_GetDisplays(&count);
    const SDL_DisplayID id = list && index >= 0 && index < count ? list[index] : SDL_GetPrimaryDisplay();
    SDL_free(list);
    return id;
}
SDL_Window* make_window(const WindowRequest& r, SDL_WindowFlags backend, std::string& error) {
    const SDL_PropertiesID p = SDL_CreateProperties();
    const SDL_DisplayID display = display_at(r.display);
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, r.title.c_str());
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, std::max(r.width, 160));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, std::max(r.height, 120));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    // Hidden until the first settings are applied, so a fullscreen start does not flash a small window.
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, Sint64(backend | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN));
    SDL_Window* w = SDL_CreateWindowWithProperties(p);
    SDL_DestroyProperties(p);
    if (!w) error = SDL_GetError();
    return w;
}
MakeDevice device_of(Backend b) {
    if (b == Backend::Vulkan) return make_vulkan_device;
#ifdef AXY_RENDERER_OPENGL
    return make_opengl_device;
#else
    return nullptr;
#endif
}
void note_failure(Backend b, const std::string& reason, std::string& all) {
    const char* name = b == Backend::Vulkan ? "Vulkan" : "OpenGL";
    log::warn(log::Cat::Renderer, "{} is not available: {}", name, reason);
    all += std::format("{}{}: {}", all.empty() ? "" : "; ", name, reason);
}
} // namespace

Opened open_window(const WindowRequest& r, Backend backend, const Options& options) {
    Opened out;
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_InitSubSystem(SDL_INIT_VIDEO)) { out.error = SDL_GetError(); return out; }
    Options o = options;
    o.hdr |= r.hdr;
    for (const Backend b : {Backend::Vulkan, Backend::OpenGL}) {
        if (backend != Backend::Auto && backend != b) continue;
        const MakeDevice device = device_of(b);
        std::string error = "not built";
#ifdef AXY_RENDERER_OPENGL
        if (b == Backend::OpenGL) set_opengl_attributes();
#endif
        SDL_Window* window = device ? make_window(r, b == Backend::Vulkan ? SDL_WINDOW_VULKAN : SDL_WINDOW_OPENGL, error) : nullptr;
        if (window) {
            if (r.fullscreen) set_window_mode(window, true, r.exclusive, r.display);
            if (!r.hidden) SDL_ShowWindow(window);
            out.renderer = make_renderer(device, {window, r.vsync}, o, error);
            if (out.renderer) { out.window = window; out.error.clear(); return out; }
            SDL_DestroyWindow(window);
        }
        note_failure(b, error, out.error);
    }
    return out;
}

std::unique_ptr<Renderer> open_offscreen(const Options& o, std::string& error, Backend backend) {
    std::string reasons;
    for (const Backend b : {Backend::Vulkan, Backend::OpenGL}) {
        if (backend != Backend::Auto && backend != b) continue;
        std::string reason = "not built";
        if (const MakeDevice device = device_of(b)) if (auto r = make_renderer(device, {}, o, reason)) return r;
        note_failure(b, reason, reasons);
    }
    error = reasons;
    return nullptr;
}

void set_window_mode(SDL_Window* window, bool fullscreen, bool exclusive, int display) {
    if (!fullscreen) { SDL_SetWindowFullscreen(window, false); return; }
    const SDL_DisplayID id = display_at(display);
    if (SDL_GetDisplayForWindow(window) != id) { // moving is only possible outside of fullscreen
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) { SDL_SetWindowFullscreen(window, false); SDL_SyncWindow(window); }
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(id), SDL_WINDOWPOS_CENTERED_DISPLAY(id));
    }
    SDL_SetWindowFullscreenMode(window, exclusive ? SDL_GetDesktopDisplayMode(id) : nullptr); // null = borderless
    if (!SDL_SetWindowFullscreen(window, true)) log::warn(log::Cat::Renderer, "fullscreen is not available: {}", SDL_GetError());
}

Rect fit(int fw, int fh, int ww, int wh) {
    if (fw <= 0 || fh <= 0 || ww <= 0 || wh <= 0) return {0, 0, float(std::max(ww, 0)), float(std::max(wh, 0))};
    const double scale = std::min(double(ww) / fw, double(wh) / fh);
    double w = fw * scale, h = fh * scale;
    // A rounding difference of the guest's even width is not worth a one pixel bar.
    if (std::abs(ww - w) < 2.01) w = ww;
    if (std::abs(wh - h) < 2.01) h = wh;
    w = std::round(w); h = std::round(h);
    return {float(std::floor((ww - w) / 2)), float(std::floor((wh - h) / 2)), float(w), float(h)};
}
} // namespace axy::render
