#pragma once
// The drawing engine beside the original's. Every call the running game makes to the original's drawing functions is repeated
// on a native canvas, text screen, counter panel and set of texture pages; then whole pictures are compared.
#include <cstdint>
#include <string>
#include <vector>
#include "engine/canvas.h"
#include "gfx/frame.h"

namespace airxonix::reference {
// Canvas::draw_particles' `not_drawn` for a call of the original's ProcessParticular: the last block of update_burst_particles
// loses its first particle, because two numbers are left in the x87 unit there. No other caller does that.
constexpr size_t lost_particles(uint32_t reference_caller) {
    constexpr uint32_t kLastBurstBlock = 0x415bd3;
    return reference_caller == kLastBurstBlock ? 1 : 0;
}

struct CanvasReport {
    uint64_t pictures = 0, equal_pictures = 0;
    uint64_t objects = 0, squares = 0, particles = 0, glints = 0, backdrops = 0, texts = 0, panels = 0, number_meshes = 0, uploads = 0;
    uint64_t exact_vertices = 0, exact_indices = 0, world_vertices = 0;
    uint64_t other_normals = 0;                         // of meshes without normals of their own, see compare_canvas_picture
    std::vector<std::string> differences;               // the first hundred
};
// After the program is loaded, before it runs. `shape` as the game is started.
void watch_canvas(const engine::Canvas::Shape& shape);
// For every picture that is presented, on the guest's main thread. Everything must be equal to the last bit; only averaged
// normals may differ, because the recorder keeps those of a mesh's first shape.
void compare_canvas_picture(const axy::gfx::Frame& original);
const CanvasReport& canvas_report();
} // namespace airxonix::reference
