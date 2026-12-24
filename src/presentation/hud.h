#pragma once
// Keeps the interface in shape when the picture is wider than the 4:3 it was laid out for.
#include <cstdint>
#include <functional>
#include "game/draw_site.h"
#include "gfx/frame.h"
#include "presentation/snapshot.h"

namespace airxonix {
// For Canvas::adjust. The publisher's picture in the menu is a 3D object in front of a camera; it moves sideways so
// that it stays in its corner. Every other 3D sign belongs in the middle.
bool place_hud(double aspect, DrawSite, gfx::Vec3& position);
std::function<bool(uint32_t site, gfx::Vec3& position)> hud_placer(double aspect);

// The engine stretches 2D pictures, digits, text and particles with the width. This undoes it: every quad gets its 4:3
// proportions back and stays at its corner or in the middle. Backgrounds fill the width without being stretched: patterns
// repeat, planes go on (backdrop.h). The counters then get their style (counters.h).
// Call it once on the finished frame.
void place_interface(gfx::Frame&, Screen);
void place_interface(gfx::Frame&);          // screen from the attached state
} // namespace airxonix
