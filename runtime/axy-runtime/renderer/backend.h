#pragma once
// Internal: how window.cpp and the tests reach the backends.
#include <memory>
#include <string>
#include "renderer/renderer.h"

namespace axy::render {
class Device;
struct BackendRequest { SDL_Window* window = nullptr; /* null = offscreen */ bool vsync = true; };
// Opens a graphics device; null and `error` when it cannot run here.
using MakeDevice = std::unique_ptr<Device> (*)(const BackendRequest&, std::string& error);
std::unique_ptr<Device> make_vulkan_device(const BackendRequest&, std::string& error);
#ifdef AXY_RENDERER_OPENGL
std::unique_ptr<Device> make_opengl_device(const BackendRequest&, std::string& error);
void set_opengl_attributes();                   // of the next window
#endif
// The renderer behind renderer.h on top of any device.
std::unique_ptr<Renderer> make_renderer(MakeDevice, const BackendRequest&, const Options&, std::string& error);

// For tests and tools. Errors and warnings of the Vulkan validation layer (AXY_VK_VALIDATION=1) or of an OpenGL debug
// context (AXY_GL_DEBUG=1) since the start:
uint32_t device_messages(Renderer&);
// One frame as a window would get it, into an image that stays on the device: for sequences and measurements. `out` reads it back.
bool draw_offscreen(Renderer&, const Scene&, int width, int height, std::string& error, gfx::Image* out = nullptr);
uint32_t pipelines_made(Renderer&);             // since the device was opened
uint32_t structures_built(Renderer&);           // acceleration structures of objects, in the last frame that traced rays
void lose_device(Renderer&);                    // the next frame finds its device lost and has to start over
bool capture_hdr(Renderer&, const Scene&, int width, int height, gfx::Image&, std::string& error); // PQ, BT.2020, 8 bits per channel
} // namespace axy::render
