#include "presentation/hud.h"
#include <algorithm>
#include <cmath>
#include <span>
#include "presentation/backdrop.h"
#include "presentation/counters.h"
#include "presentation/draw_sites.h"

namespace airxonix {
namespace {
constexpr double kOriginalAspect = 4.0 / 3.0;
bool is_wide(double aspect) { return aspect > kOriginalAspect * 1.002; }
// The page behind a menu covers the whole picture: a small pattern repeats more often, a single picture loses its top and bottom.
void unstretch_page(std::span<gfx::TlVertex> quad, float k) {
    const auto [left, right] = std::ranges::minmax(quad, {}, &gfx::TlVertex::u);
    const auto [top, bottom] = std::ranges::minmax(quad, {}, &gfx::TlVertex::v);
    const float u = (left.u + right.u) / 2, v = (top.v + bottom.v) / 2;
    const bool pattern = right.u - left.u > 1.01f;
    for (gfx::TlVertex& p : quad) {
        if (pattern) p.u = u + (p.u - u) / k;
        else p.v = v + (p.v - v) * k;
    }
}
// The engine keeps the two pictures of the counter panel square, so it enlarges them in both directions with the width.
bool is_grown_picture(std::span<const gfx::TlVertex> quad, float width) {
    const auto extent = [&](auto member) { const auto [low, high] = std::ranges::minmax(quad, {}, member); return high.*member - low.*member; };
    return quad.size() == 4 && std::fabs(extent(&gfx::TlVertex::y) - width) < 1.5f && std::fabs(extent(&gfx::TlVertex::u) - extent(&gfx::TlVertex::v)) < 0.004f;
}
void undo_stretching(gfx::Frame& f, Screen screen) {
    widen_backdrop(f);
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
            if (x1 - x0 > width * 0.95f) { unstretch_page(quad, k); continue; }
            const float anchor = !corners ? width / 2 : middle < width * 0.35f ? 0 : middle > width * 0.65f ? width : width / 2;
            if (corners && is_grown_picture(quad, x1 - x0)) for (gfx::TlVertex& v : quad) v.y *= k; // the heart and the clock hang from the upper edge
            for (gfx::TlVertex& v : quad) v.x = anchor + (v.x - anchor) * k;
        }
    }
}
} // namespace

bool place_hud(double aspect, uint32_t caller, float (&xyz)[3]) {
    if (!is_wide(aspect) || caller != draw_site::kAdvertisement) return false;
    constexpr float kCameraDepth = -0.3f;          // this camera looks along +z; at distance 1 the original sees 1 to each side
    xyz[0] += float(aspect / kOriginalAspect - 1) * (xyz[2] - kCameraDepth);
    return true;
}

std::function<bool(uint32_t, uint32_t, float (&)[3])> hud_placer(double aspect) {
    if (!is_wide(aspect)) return {};
    return [aspect](uint32_t caller, uint32_t, float (&xyz)[3]) { return place_hud(aspect, caller, xyz); };
}

void place_interface(gfx::Frame& f) {
    if (const GameState* s = state_of(&f)) place_interface(f, s->screen);
}

void place_interface(gfx::Frame& f, Screen screen) {
    if (f.height <= 0) return;
    if (is_wide(double(f.width) / f.height)) undo_stretching(f, screen);
    if (in_level(screen)) restyle_counters(f, current_counter_style());
}
} // namespace airxonix
