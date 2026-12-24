#pragma once
#include "gfx/frame.h"

namespace axy::win32 {
gfx::State render_state();                 // the Direct3D device state as of now; guest main thread
void set_screen_size(int w, int h);        // after the engine's idea of the screen was widened
} // namespace axy::win32
