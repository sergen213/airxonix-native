#include "presentation/hud.h"
#include <algorithm>
#include <span>

namespace airxonix {
namespace {
constexpr double kOriginalAspect = 4.0 / 3.0;
bool is_wide(double aspect) { return aspect > kOriginalAspect * 1.002; }
} // namespace

bool place_hud(double, uint32_t, float (&)[3]) {
    return false;
}

std::function<bool(uint32_t, uint32_t, float (&)[3])> hud_placer(double aspect) {
    if (!is_wide(aspect)) return {};
    return [aspect](uint32_t caller, uint32_t, float (&xyz)[3]) { return place_hud(aspect, caller, xyz); };
}

void place_interface(gfx::Frame& f) {
    if (const GameState* s = state_of(&f)) place_interface(f, s->screen);
}

void place_interface(gfx::Frame& f, Screen screen) {
    if (f.height <= 0 || !is_wide(double(f.width) / f.height)) return;
    const float width = float(f.width), k = float(kOriginalAspect * f.height / f.width);
    const bool corners = in_level(screen) || screen == Screen::MainMenu || screen == Screen::Closing; // elsewhere it is one centred page
    for (gfx::WorldDraw& d : f.world_draws) if (d.kind == gfx::Kind::Particles) d.size *= k;
    for (const gfx::TlDraw& d : f.tl_draws) {
        const bool particles = d.world >= 0 && f.world_draws[size_t(d.world)].kind == gfx::Kind::Particles;
        if (d.world >= 0 && !particles) continue;
        const std::span<gfx::TlVertex> all(f.tl_vertices.data() + d.first_vertex, d.vertex_count);
        const size_t step = all.size() % 4 ? all.size() : 4;
        for (size_t at = 0; at < all.size(); at += step) {
            const auto quad = all.subspan(at, step);
            const auto [left, right] = std::ranges::minmax(quad, {}, &gfx::TlVertex::x);
            const float x0 = left.x, x1 = right.x, middle = (x0 + x1) / 2;
            if (particles) {
                const auto [top, bottom] = std::ranges::minmax(quad, {}, &gfx::TlVertex::y);
                const float my = (top.y + bottom.y) / 2;
                for (gfx::TlVertex& v : quad) { v.x = middle + (v.x - middle) * k; v.y = my + (v.y - my) * k; }
                continue;
            }
            if (x1 - x0 > width * 0.95f) continue;
            const float anchor = !corners ? width / 2 : middle < width * 0.35f ? 0 : middle > width * 0.65f ? width : width / 2;
            for (gfx::TlVertex& v : quad) v.x = anchor + (v.x - anchor) * k;
        }
    }
}
} // namespace airxonix
