#pragma once
// What each draw of a frame is, and the light it gives. Based on the draw catalogue (docs/draw-catalog.md).
#include <vector>
#include "presentation/snapshot.h"
#include "renderer/renderer.h"

namespace airxonix {
namespace render = axy::render;

// One tag per world draw. `state` may be null (a frame loaded from a file).
void tag_surfaces(const gfx::Frame&, const GameState* state, std::vector<render::SurfaceTag>& out);

// Point lights in order of importance, at most `limit`.
void collect_lights(const gfx::Frame&, const std::vector<render::SurfaceTag>&, const GameState* previous, const GameState* state, float alpha,
                    double seconds, bool steady, size_t limit, std::vector<render::PointLight>& out);

// Tint of sky, sun and ground light. Brightness is not included: the draws' own colour already follows it.
struct Ambience { gfx::Vec3 sky, sun, bounce; };
Ambience ambience(const GameState*);
} // namespace airxonix
