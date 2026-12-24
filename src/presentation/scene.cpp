#include "presentation/scene.h"
#include "presentation/surfaces.h"

namespace airxonix {
void build_scene(const gfx::FramePtr& previous, const gfx::FramePtr& current, float alpha, double seconds, const Settings& settings, render::Scene& scene) {
    scene.current = current;
    scene.previous = previous && current && !current->discontinuity ? previous : nullptr;
    scene.alpha = scene.previous ? alpha : 1;
    scene.seconds = seconds;
    scene.hidden.clear();
    scene.lights.clear();
    scene.meshes.clear();
    if (!current) { scene.surfaces.clear(); return; }
    const GameState *now = state_of(current.get()), *before = state_of(scene.previous.get());
    tag_surfaces(*current, now, scene.surfaces);
    if (!settings.graphics.enhanced) return;
    const Ambience a = ambience(now);
    scene.sky = a.sky; scene.sun_color = a.sun; scene.ground_bounce = a.bounce;
    if (settings.graphics.lighting != render::Level::Off && settings.graphics.max_lights > 0)
        collect_lights(*current, scene.surfaces, before, now, scene.alpha, seconds, settings.graphics.reduced_effects || settings.graphics.reduced_flashing,
                       size_t(settings.graphics.max_lights), scene.lights);
}
} // namespace airxonix
