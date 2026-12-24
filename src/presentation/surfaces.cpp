#include "presentation/surfaces.h"

namespace airxonix {
void tag_surfaces(const gfx::Frame& f, const GameState*, std::vector<render::SurfaceTag>& out) { out.assign(f.world_draws.size(), {}); }
void collect_lights(const gfx::Frame&, const std::vector<render::SurfaceTag>&, const GameState*, const GameState*, float, double, bool, size_t, std::vector<render::PointLight>& out) { out.clear(); }
Ambience ambience(const GameState*) { return {{0.45f, 0.6f, 0.85f}, {1, 0.96f, 0.88f}, {0.3f, 0.28f, 0.2f}}; }
} // namespace airxonix
