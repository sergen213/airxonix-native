#pragma once
// What was drawn, in a form that can be compared: independent of how the two sides share vertices, join draws and number
// their textures and meshes.
#include <span>
#include <string>
#include "gfx/frame.h"
#include "reference/state_map.h"

namespace airxonix::reference {
// How far a frame had come at some moment.
struct PictureMark {
    size_t order = 0, clears = 0, exact_draws = 0, exact_indices = 0, world_draws = 0;
    static PictureMark of(const axy::gfx::Frame&);
};

// The pictures of the original's textures are recognised by what SetTexture was last asked for: called by the harness.
void watch_page(uint32_t page);

struct PictureChecks { bool normals = true, sites = true, meshes = true; };
// Compares what the original added to `theirs` since `from` with the whole of `ours`. `models` names the native meshes.
void compare_pictures(const axy::gfx::Frame& ours, const axy::gfx::Frame& theirs, const PictureMark& from, const game::Models& models,
                      Differences&, const PictureChecks& = {}, size_t limit = 20);
// One line for each thing in a picture, for reports.
std::string describe(const axy::gfx::Frame&, const PictureMark& from = {}, size_t lines = 12);
} // namespace airxonix::reference
