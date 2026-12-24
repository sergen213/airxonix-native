#pragma once
// What each draw of a frame is, and the light it gives. Based on the draw catalogue (docs/rendering-analysis.md); the table
// of callers is draw_sites.h, what the kinds mean is in docs/materials.md, the lights are in docs/lighting.md.
#include <vector>
#include "presentation/snapshot.h"
#include "renderer/renderer.h"

namespace airxonix {
namespace render = axy::render;

// One tag per world draw. `state` may be null (a frame loaded from a file).
void tag_surfaces(const gfx::Frame&, const GameState* state, std::vector<render::SurfaceTag>& out);

// Point lights of what the state shows, the most important first, at most `limit` in `out`. Lights that are there already
// (from effects) stay in front. steady: nothing pulses or flickers.
void collect_lights(const gfx::Frame&, const GameState* previous, const GameState* state, float alpha, double seconds, bool steady, size_t limit,
                    std::vector<render::PointLight>& out);

gfx::Vec3 bonus_color(BonusKind);                      // linear light
inline constexpr gfx::Vec3 kTrailColor{1, 0.82f, 0.45f}, kFireColor{1, 0.36f, 0.08f}, kChaserColor{1, 0.12f, 0.08f}, kDeviceColor{0.75f, 0.95f, 1};

// 0 … 1: how far the chaser's dome is raised; it beeps once per round.
float chaser_pulse(const gfx::Frame&);

// Brightness the game gives to the whole picture through the colour of its draws: fades and the surprise that turns off the light.
float picture_brightness(const gfx::Frame&);

// Tint of sky, sun and ground light, mixed from the level's surroundings. Brightness is not included: the draws' own colour
// already follows it.
struct Ambience { gfx::Vec3 sky, sun, bounce; };
Ambience ambience(const gfx::Frame&, const GameState*);
} // namespace airxonix
