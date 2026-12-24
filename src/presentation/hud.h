#pragma once
// Keeps the interface in shape when the picture is wider than the 4:3 it was laid out for.
#include <cstdint>
#include <functional>
#include "gfx/frame.h"
#include "presentation/snapshot.h"

namespace airxonix {
// For StartOptions::adjust. The heart, the clock and the menu's logo are 3D objects at fixed places in front of a second
// camera; they move sideways so that they keep their distance to the corner.
bool place_hud(double aspect, uint32_t caller, float (&xyz)[3]);
std::function<bool(uint32_t caller, uint32_t source, float (&xyz)[3])> hud_placer(double aspect);

// The engine stretches 2D pictures, digits, text and particles with the width. This undoes it: every quad gets its 4:3
// proportions back and stays at its corner or in the middle. Backgrounds over the whole width stay.
// Call it once on the finished frame in Host::present(): the engine emits its text only at the very end of a frame.
void place_interface(gfx::Frame&, Screen);
void place_interface(gfx::Frame&);          // screen from the attached state
} // namespace airxonix
