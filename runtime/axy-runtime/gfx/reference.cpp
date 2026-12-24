#include "gfx/reference.h"
#include <algorithm>
#include <cmath>

namespace axy::gfx {
namespace {
struct Color { float r, g, b, a; };
Color unpack_rgba(uint32_t c) { return {float(c & 255) / 255, float(c >> 8 & 255) / 255, float(c >> 16 & 255) / 255, float(c >> 24) / 255}; }
Color unpack_argb(uint32_t c) { return {float(c >> 16 & 255) / 255, float(c >> 8 & 255) / 255, float(c & 255) / 255, float(c >> 24) / 255}; }
uint32_t pack(Color c) {
    const auto b = [](float v) { return uint32_t(std::clamp(v, 0.f, 1.f) * 255 + 0.5f); };
    return b(c.r) | b(c.g) << 8 | b(c.b) << 16 | 0xff000000;
}
Color lerp(Color a, Color b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}; }
Color sample(const Texture& t, float u, float v, bool linear) {
    const auto at = [&](int x, int y) { return unpack_rgba((*t.rgba)[size_t(y & (t.height - 1)) * size_t(t.width) + size_t(x & (t.width - 1))]); };
    const float x = u * float(t.width), y = v * float(t.height);
    if (!linear) return at(int(std::floor(x)), int(std::floor(y)));
    const float fx = std::floor(x - 0.5f), fy = std::floor(y - 0.5f), ax = x - 0.5f - fx, ay = y - 0.5f - fy;
    const int ix = int(fx), iy = int(fy);
    return lerp(lerp(at(ix, iy), at(ix + 1, iy), ax), lerp(at(ix, iy + 1), at(ix + 1, iy + 1), ax), ay);
}
bool depth_passes(uint8_t f, float z, float old) {
    switch (f) { case 1: return false; case 2: return z < old; case 3: return z == old; case 4: return z <= old; case 5: return z > old; case 6: return z != old; case 7: return z >= old; default: return true; }
}
Color factor(uint8_t blend, Color s, Color d) {
    switch (blend) {
    case 1: return {0, 0, 0, 0}; case 3: return s; case 4: return {1 - s.r, 1 - s.g, 1 - s.b, 1 - s.a};
    case 5: return {s.a, s.a, s.a, s.a}; case 6: { const float i = 1 - s.a; return {i, i, i, i}; }
    case 9: return d; case 10: return {1 - d.r, 1 - d.g, 1 - d.b, 1 - d.a};
    default: return {1, 1, 1, 1};
    }
}
} // namespace

Image rasterize(const Frame& f, int width, int height) {
    Image out{width, height, std::vector<uint32_t>(size_t(width) * size_t(height), 0xff000000)};
    std::vector<float> depth(out.rgba.size(), 1);
    const float sx = float(width) / float(f.width), sy = float(height) / float(f.height);
    for (const OrderItem& item : f.order) {
        if (item.type == OrderItem::Clear) {
            const ClearOp& c = f.clears[item.index];
            if (c.target) std::ranges::fill(out.rgba, pack(unpack_argb(c.color)));
            if (c.depth) std::ranges::fill(depth, c.z);
            continue;
        }
        if (item.type != OrderItem::Tl) continue;
        const TlDraw& d = f.tl_draws[item.index];
        const Texture* tex = d.state.texture < f.textures.size() ? &f.textures[d.state.texture] : nullptr;
        for (uint32_t i = 0; i + 2 < d.index_count; i += 3) {
            const TlVertex* v[3];
            for (uint32_t k = 0; k < 3; ++k) v[k] = &f.tl_vertices[d.first_vertex + f.tl_indices[d.first_index + i + k]];
            // Direct3D 7 has pixel centres at whole coordinates, this picture at halves.
            const float x[3] = {(v[0]->x + 0.5f) * sx, (v[1]->x + 0.5f) * sx, (v[2]->x + 0.5f) * sx}, y[3] = {(v[0]->y + 0.5f) * sy, (v[1]->y + 0.5f) * sy, (v[2]->y + 0.5f) * sy};
            const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (!(std::fabs(area) > 1e-6f)) continue;
            bool owns[3];                       // a pixel centre exactly on an edge belongs to the triangle right of or below it
            for (int k = 0; k < 3; ++k) {
                const int a = (k + 1) % 3, b = (k + 2) % 3;
                const float dx = area > 0 ? x[b] - x[a] : x[a] - x[b], dy = area > 0 ? y[b] - y[a] : y[a] - y[b];
                owns[k] = dy < 0 || (dy == 0 && dx > 0);
            }
            const int x0 = std::max(int(std::floor(std::min({x[0], x[1], x[2]}))), 0), x1 = std::min(int(std::ceil(std::max({x[0], x[1], x[2]}))), width);
            const int y0 = std::max(int(std::floor(std::min({y[0], y[1], y[2]}))), 0), y1 = std::min(int(std::ceil(std::max({y[0], y[1], y[2]}))), height);
            const Color c[3] = {unpack_argb(v[0]->color), unpack_argb(v[1]->color), unpack_argb(v[2]->color)};
            for (int py = y0; py < y1; ++py) for (int px = x0; px < x1; ++px) {
                const float cx = float(px) + 0.5f, cy = float(py) + 0.5f;
                float w[3];
                for (int k = 0; k < 3; ++k) { const int a = (k + 1) % 3, b = (k + 2) % 3; w[k] = ((x[a] - cx) * (y[b] - cy) - (x[b] - cx) * (y[a] - cy)) / area; }
                if (w[0] < 0 || w[1] < 0 || w[2] < 0 || (w[0] == 0 && !owns[0]) || (w[1] == 0 && !owns[1]) || (w[2] == 0 && !owns[2])) continue;
                const size_t at = size_t(py) * size_t(width) + size_t(px);
                const float z = w[0] * v[0]->z + w[1] * v[1]->z + w[2] * v[2]->z;
                if (d.state.z_enable && !depth_passes(d.state.z_func, z, depth[at])) continue;
                const float q0 = w[0] * v[0]->rhw, q1 = w[1] * v[1]->rhw, q2 = w[2] * v[2]->rhw, q = 1 / (q0 + q1 + q2);
                Color s{(c[0].r * q0 + c[1].r * q1 + c[2].r * q2) * q, (c[0].g * q0 + c[1].g * q1 + c[2].g * q2) * q, (c[0].b * q0 + c[1].b * q1 + c[2].b * q2) * q, 1};
                if (tex) {
                    const Color t = sample(*tex, (v[0]->u * q0 + v[1]->u * q1 + v[2]->u * q2) * q, (v[0]->v * q0 + v[1]->v * q1 + v[2]->v * q2) * q, d.state.linear);
                    s = {s.r * t.r, s.g * t.g, s.b * t.b, t.a};
                }
                if (d.state.blend) {
                    const Color old = unpack_rgba(out.rgba[at]), a = factor(d.state.src_blend, s, old), b = factor(d.state.dst_blend, s, old);
                    s = {s.r * a.r + old.r * b.r, s.g * a.g + old.g * b.g, s.b * a.b + old.b * b.b, 1};
                }
                out.rgba[at] = pack(s);
                if (d.state.z_enable && d.state.z_write) depth[at] = z;
            }
        }
    }
    return out;
}
} // namespace axy::gfx
