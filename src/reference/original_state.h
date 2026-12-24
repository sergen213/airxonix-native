#pragma once
#include <memory>
#include "presentation/snapshot.h"

namespace airxonix {
// Guest main thread, while a frame is being finished. Safe in every screen; nullptr before the game has started.
std::shared_ptr<const GameState> read_state();
// For proton::set_frame_hook: attaches the state, marks discontinuities against the previous frame.
void finish_frame(gfx::Frame&);
} // namespace airxonix
