#pragma once
// A small made-up scene in both descriptions of a frame: world draws, and the transformed draws the engine would have
// produced from them. Nothing in here comes from a game.
#include <cmath>
#include "common/math.h"
#include "gfx/frame.h"

namespace synthetic {
using namespace axy::render;
using axy::gfx::Frame, axy::gfx::Kind, axy::gfx::OrderItem, axy::gfx::State, axy::gfx::WorldDraw, axy::gfx::WorldVertex;

inline const Vec3 kTowardLight = normalize(Vec3{-0.3f, 0.9f, -0.3f});
constexpr float kStrength = 0.8f, kAmbient = 0.2f;
inline float lambert(Vec3 n) { return kAmbient + kStrength * std::max(dot(n, kTowardLight), 0.f); }

inline axy::gfx::Camera camera(Vec3 position = {0, 0.09f, -0.16f}, float pitch = 0.45f, float yaw = 0) {
    axy::gfx::Camera c;
    c.position = position;
    c.forward = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    c.right = normalize(cross(Vec3{0, 1, 0}, c.forward));
    c.down = cross(c.right, c.forward) * -1.f;
    if (c.down.y > 0) c.down = c.down * -1.f;
    c.tan_x = 1; c.tan_y = 0.75f; c.near_z = 0.001f;
    return c;
}
inline axy::gfx::Texture checker(uint32_t, uint32_t a, uint32_t b, int size = 64) {
    auto p = std::make_shared<std::vector<uint32_t>>();
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) p->push_back(((x / 8 + y / 8) & 1 ? a : b) + uint32_t((x * 5 + y * 3) % 32));
    return {a * 31 + b, 1, size, size, std::move(p)}; // an id stands for one surface, so it follows the content here
}
struct Shape { std::vector<WorldVertex> vertices; std::vector<uint32_t> indices; };
inline Shape sphere(float r, int rings = 10, int sides = 14) {
    Shape s;
    for (int i = 0; i <= rings; ++i) for (int k = 0; k <= sides; ++k) {
        const float a = float(i) / float(rings) * 3.14159265f, b = float(k % sides) / float(sides) * 6.2831853f;
        const Vec3 n{std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)};
        s.vertices.push_back({n * r, lambert(n), n, float(k) / float(sides) * 2, float(i) / float(rings)});
    }
    const uint32_t w = uint32_t(sides) + 1;
    for (uint32_t i = 0; i < uint32_t(rings); ++i) for (uint32_t k = 0; k < uint32_t(sides); ++k) {
        const uint32_t a = i * w + k, b = a + 1, c = a + w, d = c + 1;
        if (i) s.indices.insert(s.indices.end(), {a, b, d});
        if (i + 1 < uint32_t(rings)) s.indices.insert(s.indices.end(), {a, d, c});
    }
    return s;
}
inline Shape box(Vec3 h) {
    Shape s;
    for (int axis = 0; axis < 3; ++axis) for (int side = -1; side <= 1; side += 2) {
        const auto pick = [&](int i) { return i == 0 ? Vec3{1, 0, 0} : i == 1 ? Vec3{0, 1, 0} : Vec3{0, 0, 1}; };
        const Vec3 n = pick(axis) * float(side), u = pick((axis + 1) % 3), v = pick((axis + 2) % 3);
        const uint32_t first = uint32_t(s.vertices.size());
        for (int k = 0; k < 4; ++k) {
            const Vec3 p = n + u * (k == 1 || k == 2 ? 1.f : -1.f) + v * (k >= 2 ? 1.f : -1.f);
            s.vertices.push_back({p * h, lambert(n), n, k == 1 || k == 2 ? 1.f : 0.f, k >= 2 ? 1.f : 0.f});
        }
        if (side > 0) s.indices.insert(s.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
        else s.indices.insert(s.indices.end(), {first, first + 2, first + 1, first, first + 3, first + 2});
    }
    return s;
}
inline Shape plane(float half, float y, float light, int cells = 8) {
    Shape s;
    for (int z = 0; z <= cells; ++z) for (int x = 0; x <= cells; ++x)
        s.vertices.push_back({{(float(x) / float(cells) * 2 - 1) * half, y, (float(z) / float(cells) * 2 - 1) * half}, light, {0, 1, 0}, float(x), float(z)});
    const uint32_t w = uint32_t(cells) + 1;
    for (uint32_t z = 0; z < uint32_t(cells); ++z) for (uint32_t x = 0; x < uint32_t(cells); ++x) {
        const uint32_t a = z * w + x;
        s.indices.insert(s.indices.end(), {a, a + w, a + 1, a + 1, a + w, a + w + 1});
    }
    return s;
}

class Builder {
public:
    explicit Builder(axy::gfx::Camera c = camera(), int width = 640, int height = 480) { f_->width = width; f_->height = height; f_->step_ms = 8; f_->cameras.push_back(c); f_->light = {kTowardLight * -1.f, kStrength, kAmbient}; }
    Builder& texture(axy::gfx::Texture t) { f_->textures.push_back(std::move(t)); return *this; }
    // Adds the world draw and, projected like the engine does it, its transformed twin.
    WorldDraw& add(const Shape& shape, Vec3 origin, uint32_t source, State state, Vec3 rgb = {1, 1, 1}, uint32_t occurrence = 0) {
        Frame& f = *f_;
        WorldDraw d;
        d.source = source; d.occurrence = occurrence; d.state = state; d.origin = origin; d.rgb = rgb;
        d.first_vertex = uint32_t(f.world_vertices.size()); d.vertex_count = uint32_t(shape.vertices.size());
        d.first_index = uint32_t(f.world_indices.size()); d.index_count = uint32_t(shape.indices.size());
        f.world_vertices.insert(f.world_vertices.end(), shape.vertices.begin(), shape.vertices.end());
        f.world_indices.insert(f.world_indices.end(), shape.indices.begin(), shape.indices.end());
        const int32_t index = int32_t(f.world_draws.size());
        f.order.push_back({OrderItem::World, uint32_t(index)});
        f.world_draws.push_back(d);

        const axy::gfx::Camera& c = f.cameras.back();
        axy::gfx::TlDraw t{uint32_t(f.tl_vertices.size()), d.vertex_count, uint32_t(f.tl_indices.size()), 0, state, index};
        for (const WorldVertex& v : shape.vertices) {
            const Vec3 p = v.pos + origin - c.position;
            const float z = dot(p, c.forward);
            const auto b = [](float x) { return uint32_t(std::clamp(x, 0.f, 1.f) * 255 + 0.5f); };
            f.tl_vertices.push_back({(dot(p, c.right) / z / c.tan_x * 0.5f + 0.5f) * float(f.width), (dot(p, c.down) / z / c.tan_y * 0.5f + 0.5f) * float(f.height), z, 1 / z,
                                     b(v.light * rgb.x) << 16 | b(v.light * rgb.y) << 8 | b(v.light * rgb.z), 0, v.u, v.v});
        }
        for (size_t i = 0; i < shape.indices.size(); i += 3) {
            const auto &a = f.tl_vertices[t.first_vertex + shape.indices[i]], &b = f.tl_vertices[t.first_vertex + shape.indices[i + 1]], &g = f.tl_vertices[t.first_vertex + shape.indices[i + 2]];
            if (!((g.y - b.y) * (a.x - b.x) - (g.x - b.x) * (a.y - b.y) < 0)) continue; // the engine's facing rule
            for (int k = 0; k < 3; ++k) f.tl_indices.push_back(uint16_t(shape.indices[i + size_t(k)]));
            t.index_count += 3;
        }
        f.order.push_back({OrderItem::Tl, uint32_t(f.tl_draws.size())});
        f.tl_draws.push_back(t);
        return f.world_draws.back();
    }
    Builder& rectangle(float x, float y, float w, float h, uint32_t argb, State state, float z = 0.5f) {
        Frame& f = *f_;
        axy::gfx::TlDraw t{uint32_t(f.tl_vertices.size()), 4, uint32_t(f.tl_indices.size()), 6, state, -1};
        for (int k = 0; k < 4; ++k) f.tl_vertices.push_back({x + (k == 1 || k == 2 ? w : 0), y + (k >= 2 ? h : 0), z, 1 / z, argb, 0, k == 1 || k == 2 ? 1.f : 0.f, k >= 2 ? 1.f : 0.f});
        for (uint16_t k : {0, 1, 2, 0, 2, 3}) f.tl_indices.push_back(k);
        f.order.push_back({OrderItem::Tl, uint32_t(f.tl_draws.size())});
        f.tl_draws.push_back(t);
        return *this;
    }
    std::shared_ptr<Frame> done() { return f_; }

private:
    std::shared_ptr<Frame> f_ = std::make_shared<Frame>();
};

inline State state(uint8_t texture, uint8_t z_func = 4, bool additive = false) { State s; s.texture = texture; s.z_func = z_func; s.blend = additive; if (additive) s.src_blend = s.dst_blend = 2; return s; }

// Ground, a drawn shadow, a ball, a box, a glow and an interface rectangle.
inline std::shared_ptr<Frame> scene(float ball_x = 0.02f, axy::gfx::Camera c = camera()) {
    Builder b(c);
    b.texture(checker(1, 0xff60707fu, 0xff405060u)).texture(checker(2, 0xff2030a0u, 0xff4060c0u)).texture(checker(3, 0xff309040u, 0xff205020u));
    b.add(plane(0.12f, 0, 0.8f), {0, 0, 0}, 0x100, state(0, 8));
    Shape blob = plane(0.012f, 0, 0.25f, 1);
    b.add(blob, {ball_x + 0.006f, 0, 0.006f}, 0x200, state(0, 8));
    b.add(sphere(0.014f), {ball_x, 0.0145f, 0}, 0x300, state(1));
    b.add(box({0.012f, 0.008f, 0.02f}), {-0.045f, 0.0081f, 0.01f}, 0x400, state(2), {0.9f, 1, 0.8f});
    b.add(sphere(0.008f, 6, 8), {0.03f, 0.03f, -0.02f}, 0x500, state(1, 4, true), {0.4f, 0.4f, 0.7f}).lit = false;
    b.rectangle(20, 420, 180, 40, 0xffc0a020u, state(axy::gfx::kNoTexture, 8));
    return b.done();
}
} // namespace synthetic
