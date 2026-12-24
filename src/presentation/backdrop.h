#pragma once
// The painted surroundings: a plane far below the field, floor and sky of the menus. The original's planes end where a 4:3
// picture ends.
#include <optional>
#include "gfx/frame.h"
#include "renderer/renderer.h"

namespace airxonix {
namespace gfx = axy::gfx;
namespace render = axy::render;

// Continues the planes sideways until they fill the frame's width, in both descriptions of the picture. Wide pictures only.
void widen_backdrop(gfx::Frame&);

inline constexpr float kBackdropHeight = -0.04f;
inline constexpr float kBackdropLeft = -5, kBackdropRight = 6, kBackdropNear = -3, kBackdropFar = 7; // as Enhanced builds it
inline constexpr float kBackdropRepeats = 8;       // of the pattern per world unit
// The plane below the field without the hole that the original cuts out behind the field; `drift` = its slow movement in
// texture units. Replaces the content of `mesh`.
void build_backdrop(float drift, render::Scene::Mesh& mesh);
// The drift between two frames, as it is at `alpha`. Empty without the plane.
std::optional<float> backdrop_drift(const gfx::Frame* previous, const gfx::Frame& current, float alpha);
} // namespace airxonix
