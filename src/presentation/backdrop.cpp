#include "presentation/backdrop.h"
#include <array>
#include <span>
#include "presentation/draw_sites.h"
#include "presentation/vectors.h"

namespace airxonix {
namespace {
constexpr double kOriginalAspect = 4.0 / 3.0;

struct ClipVertex { float x, y, depth, light, u, v; }; // x and y in half pictures at distance 1, times the depth
ClipVertex between(const ClipVertex& a, const ClipVertex& b, float t) {
    return {mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.depth, b.depth, t), mix(a.light, b.light, t), mix(a.u, b.u, t), mix(a.v, b.v, t)};
}
struct Polygon {
    std::array<ClipVertex, 12> points;
    size_t count = 0;
    void add(const ClipVertex& p) { if (count < points.size()) points[count++] = p; }
};
// Sutherland-Hodgman against the four sides of the picture and the near plane.
Polygon clipped(Polygon in, float near_z) {
    const auto inside = [&](const ClipVertex& p, int plane) {
        switch (plane) {
        case 0: return p.depth - near_z;
        case 1: return p.depth + p.x;
        case 2: return p.depth - p.x;
        case 3: return p.depth + p.y;
        default: return p.depth - p.y;
        }
    };
    for (int plane = 0; plane < 5; ++plane) {
        Polygon out;
        for (size_t i = 0; i < in.count; ++i) {
            const ClipVertex &a = in.points[i], &b = in.points[(i + 1) % in.count];
            const float da = inside(a, plane), db = inside(b, plane);
            if (da >= 0) out.add(a);
            if ((da >= 0) != (db >= 0)) out.add(between(a, b, da / (da - db)));
        }
        in = out;
    }
    return in;
}

uint32_t shade(float light, Vec3 rgb) {
    const auto byte = [&](float c) { return uint32_t(std::clamp(c * light, 0.f, 1.f) * 255.f); };
    return byte(rgb.x) << 16 | byte(rgb.y) << 8 | byte(rgb.z);
}

// The outer edge moves outwards; what lies on it is found by its x, and everything else is linear in x along the plane.
bool widen(gfx::Frame& f, uint32_t index, float reach) {
    gfx::WorldDraw& d = f.world_draws[index];
    if (d.camera >= f.cameras.size() || d.vertex_count < 4) return false;
    const std::span<const gfx::WorldVertex> old(f.world_vertices.data() + d.first_vertex, d.vertex_count);
    const auto [left, right] = std::ranges::minmax(old, {}, [](const gfx::WorldVertex& v) { return v.pos.x; });
    const float width = right.pos.x - left.pos.x;
    const float repeats = width > 0 ? (right.u - left.u) / width : 0;
    std::vector<gfx::WorldVertex> moved(old.begin(), old.end());
    for (gfx::WorldVertex& v : moved) {
        const float shift = v.pos.x < left.pos.x + 1e-5f ? -reach : v.pos.x > right.pos.x - 1e-5f ? reach : 0;
        v.pos.x += shift; v.u += shift * repeats;
    }
    d.first_vertex = uint32_t(f.world_vertices.size());
    f.world_vertices.insert(f.world_vertices.end(), moved.begin(), moved.end());

    const auto tl = std::ranges::find(f.tl_draws, int32_t(index), &gfx::TlDraw::world);
    if (tl == f.tl_draws.end()) return true;
    const gfx::Camera& c = f.cameras[d.camera];
    const uint32_t specular = tl->vertex_count ? f.tl_vertices[tl->first_vertex].specular : 0;
    tl->first_vertex = uint32_t(f.tl_vertices.size()); tl->first_index = uint32_t(f.tl_indices.size());
    tl->vertex_count = tl->index_count = 0;
    for (uint32_t t = 0; t + 2 < d.index_count; t += 3) {
        Polygon p;
        for (uint32_t k = 0; k < 3; ++k) {
            const gfx::WorldVertex& v = moved[f.world_indices[d.first_index + t + k]];
            const Vec3 to = v.pos + d.origin - c.position;
            p.add({dot(c.right, to) / c.tan_x, dot(c.down, to) / c.tan_y, dot(c.forward, to), v.light, v.u, v.v});
        }
        p = clipped(p, c.near_z);
        const uint32_t base = tl->vertex_count;
        for (size_t i = 0; i < p.count; ++i) {
            const ClipVertex& v = p.points[i];
            const float inverse = 1 / v.depth;     // the engine writes the distance itself as z
            f.tl_vertices.push_back({(v.x * inverse + 1) * 0.5f * float(f.width), (v.y * inverse + 1) * 0.5f * float(f.height), std::min(v.depth, 1.f), inverse, shade(v.light, d.rgb), specular, v.u, v.v});
            if (i >= 2) for (const uint32_t k : {base, base + uint32_t(i) - 1, base + uint32_t(i)}) f.tl_indices.push_back(uint16_t(k));
        }
        tl->vertex_count += uint32_t(p.count);
        if (p.count > 2) tl->index_count += uint32_t(p.count - 2) * 3;
    }
    return true;
}
const gfx::WorldVertex* plane_corner(const gfx::Frame& f) { // the corner at x = 0, z = 0; its v is the drift
    const auto d = std::ranges::find(f.world_draws, draw_site::kBackdrop, &gfx::WorldDraw::caller);
    return d != f.world_draws.end() && d->vertex_count ? &f.world_vertices[d->first_vertex] : nullptr;
}
} // namespace

void widen_backdrop(gfx::Frame& f) {
    if (f.height <= 0 || double(f.width) / f.height <= kOriginalAspect * 1.002) return;
    for (uint32_t i = 0; i < f.world_draws.size(); ++i) {
        const uint32_t caller = f.world_draws[i].caller;
        if (caller == draw_site::kBackdrop || caller == draw_site::kMenuFloor || caller == draw_site::kMenuSky) widen(f, i, 4);
    }
}

std::optional<float> backdrop_drift(const gfx::Frame* previous, const gfx::Frame& current, float alpha) {
    const gfx::WorldVertex* now = plane_corner(current);
    if (!now) return {};
    const float drift = now->v - now->pos.z * kBackdropRepeats;
    const gfx::WorldVertex* before = previous ? plane_corner(*previous) : nullptr;
    if (!before) return drift;
    float step = drift - (before->v - before->pos.z * kBackdropRepeats);
    step -= std::round(step);                      // it starts again at 1
    return drift - step * (1 - alpha);
}

void build_backdrop(float drift, render::Scene::Mesh& m) {
    struct Row { float z, light; };
    constexpr Row kRows[] = {{-3, 1}, {0, 1}, {1.2f, 0}, {7, 0}}; // the original darkens it towards the horizon
    constexpr float kLeft = -5, kRight = 6;
    m.vertices.clear(); m.indices.clear();
    for (const Row& r : kRows) for (const float x : {kLeft, kRight})
        m.vertices.push_back({{x, kBackdropHeight, r.z}, r.light, {0, 1, 0}, x * kBackdropRepeats, r.z * kBackdropRepeats + drift});
    for (uint32_t r = 0; r + 1 < std::size(kRows); ++r)
        for (const uint32_t k : {0u, 2u, 3u, 0u, 3u, 1u}) m.indices.push_back(r * 2 + k);
}
} // namespace airxonix
