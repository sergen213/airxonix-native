#pragma once
// Turns two simulation steps into what the renderer shows between them.
#include "app/settings.h"
#include "presentation/snapshot.h"

namespace airxonix {
// Main thread, once per presented frame. `scene` should be the same object every time: its buffers are reused.
// `previous` may be null. alpha: 0 = previous, 1 = current. seconds: presentation time, for cosmetic movement only.
void build_scene(const gfx::FramePtr& previous, const gfx::FramePtr& current, float alpha, double seconds, const Settings&, render::Scene& scene);
} // namespace airxonix
