#pragma once
// Where things are between two simulation steps. Velocities are in world units per ms.
#include "presentation/snapshot.h"

namespace airxonix {
// Balls and mines go straight on. One that turned around in between goes on to the turning point and comes back from it, on
// each axis for itself; one that could not have come here in this time jumps.
gfx::Vec3 ball_position(const BallState& before, const BallState& now, float step_ms, float alpha);
gfx::Vec3 mine_position(const MineState& before, const MineState& now, float step_ms, float alpha);
// The device goes through the middle of the cell in which it turned instead of cutting the corner. `before` may be null.
gfx::Vec3 player_position(const GameState* before, const GameState& now, float alpha);
} // namespace airxonix
