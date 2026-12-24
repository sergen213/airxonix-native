#pragma once
// Made-up states and frames in the shape the game's have. No game data.
#include <memory>
#include "gfx/frame.h"
#include "presentation/draw_sites.h"
#include "presentation/snapshot.h"
#include "presentation/vectors.h"

namespace synthetic {
using namespace airxonix;
namespace gfx = axy::gfx;

inline std::shared_ptr<GameState> playing_state() {
    auto s = std::make_shared<GameState>();
    s->screen = Screen::Play; s->level = 1; s->step_ms = 8;
    for (int z = 0; z < kFieldCells; ++z) for (int x = 0; x < kFieldCells; ++x)
        s->field[size_t(z * kFieldCells + x)] = uint8_t(x == 0 || z == 0 || x == kFieldCells - 1 || z == kFieldCells - 1 ? FieldCell::Filled : FieldCell::Open);
    s->player.position = cell_centre(32, 0, kFilledHeight);
    return s;
}
inline void fill(GameState& s, int left, int near, int right, int far, uint8_t value = uint8_t(FieldCell::Filled)) {
    for (int z = near; z <= far; ++z) for (int x = left; x <= right; ++x) s.field[size_t(z * kFieldCells + x)] = value;
}

// The view during play.
inline gfx::Camera play_camera(double aspect = 4.0 / 3.0) {
    gfx::Camera c;
    c.position = {0.5f, 0.103f, 0.3445f};
    c.forward = {0, -0.8f, 0.6f}; c.right = {1, 0, 0}; c.down = {0, -0.6f, -0.8f};
    c.tan_y = 0.75f; c.tan_x = float(0.75 * aspect);
    return c;
}
inline gfx::Texture plain_texture(uint32_t id, uint32_t color, int size = 8) {
    return {id, 1, size, size, std::make_shared<const std::vector<uint32_t>>(size_t(size * size), color)};
}
struct FrameBuilder {
    std::shared_ptr<gfx::Frame> frame = std::make_shared<gfx::Frame>();
    explicit FrameBuilder(double aspect = 4.0 / 3.0, int height = 960) {
        frame->height = height; frame->width = int(aspect * height + 0.5);
        frame->cameras.push_back(play_camera(aspect));
        for (uint32_t i = 0; i < 4; ++i) frame->textures.push_back(plain_texture(i + 1, 0xff406080u));
    }
    uint32_t object(DrawSite site, Vec3 origin, const std::vector<gfx::WorldVertex>& vertices, const std::vector<uint32_t>& indices, uint8_t texture = 3, uint32_t source = 0x1000) {
        gfx::WorldDraw d;
        d.caller = uint32_t(site); d.source = source; d.origin = origin; d.state.texture = texture;
        for (const auto& w : frame->world_draws) d.occurrence += w.source == source;
        d.first_vertex = uint32_t(frame->world_vertices.size()); d.vertex_count = uint32_t(vertices.size());
        d.first_index = uint32_t(frame->world_indices.size()); d.index_count = uint32_t(indices.size());
        frame->world_vertices.insert(frame->world_vertices.end(), vertices.begin(), vertices.end());
        frame->world_indices.insert(frame->world_indices.end(), indices.begin(), indices.end());
        frame->world_draws.push_back(d);
        frame->order.push_back({gfx::OrderItem::World, uint32_t(frame->world_draws.size() - 1)});
        return uint32_t(frame->world_draws.size() - 1);
    }
    uint32_t flat_square(DrawSite site, float low, float high, float y, uint8_t texture) {
        std::vector<gfx::WorldVertex> v;
        for (const auto& [x, z] : {std::pair{low, low}, {low, high}, {high, high}, {high, low}}) v.push_back({{x, y, z}, 1, {0, 1, 0}, x, z});
        return object(site, {}, v, {0, 1, 2, 0, 2, 3}, texture, 0x57000 + texture);
    }
    void field() {
        flat_square(DrawSite::Border, 0.3875f, 0.6125f, kFilledHeight, 0);
        flat_square(DrawSite::Floor, 0.4f, 0.6f, 0, 1);
    }
    // An octahedron, turned by `angle` around z.
    uint32_t ball(DrawSite site, Vec3 centre, float angle = 0, float radius = 0.005f, uint32_t source = 0x2000) {
        std::vector<gfx::WorldVertex> v;
        float u = 0;
        for (const Vec3 n : {Vec3{0, 1, 0}, Vec3{1, 0, 0}, Vec3{0, 0, 1}, Vec3{-1, 0, 0}, Vec3{0, 0, -1}, Vec3{0, -1, 0}}) {
            const Vec3 turned{n.x * std::cos(angle) - n.y * std::sin(angle), n.x * std::sin(angle) + n.y * std::cos(angle), n.z};
            v.push_back({turned * radius, 1, turned, u += 0.1f, n.y});
        }
        std::vector<uint32_t> faces{0, 2, 1, 0, 3, 2, 0, 4, 3, 0, 1, 4, 5, 1, 2, 5, 2, 3, 5, 3, 4, 5, 4, 1};
        v.insert(v.end(), v.begin(), v.end());     // two seams, as real balls have
        for (size_t i = 0, n = faces.size(); i < n; ++i) faces.push_back(faces[i] + 6);
        return object(site, centre, v, faces, 3, source);
    }
    void particles(DrawSite site, const std::vector<Vec3>& centres, float size) {
        std::vector<gfx::WorldVertex> v;
        for (const Vec3 c : centres) v.push_back({c, 1, {0, 1, 0}, 0, 0});
        auto& d = frame->world_draws[object(site, {}, v, {}, 3, 0x3000)];
        d.kind = gfx::Kind::Particles; d.size = size;
    }
    void picture(float x0, float y0, float x1, float y1, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1) {
        const auto first = uint32_t(frame->tl_vertices.size()), first_index = uint32_t(frame->tl_indices.size());
        for (const auto& [x, y, u, v] : {std::tuple{x0, y1, u0, v1}, {x0, y0, u0, v0}, {x1, y1, u1, v1}, {x1, y0, u1, v0}}) frame->tl_vertices.push_back({x, y, 0.02f, 50, 0xffffff, 0, u, v});
        for (const uint16_t k : {0, 1, 2, 2, 1, 3}) frame->tl_indices.push_back(k);
        frame->tl_draws.push_back({first, 4, first_index, 6, {.texture = 3}, -1});
        frame->order.push_back({gfx::OrderItem::Tl, uint32_t(frame->tl_draws.size() - 1)});
    }
    std::shared_ptr<const gfx::Frame> with(std::shared_ptr<const GameState> s, uint64_t tick) {
        frame->tick = tick; frame->step_ms = uint32_t(s->step_ms); frame->game = std::move(s);
        return frame;
    }
};
// A frame of play as the presentation sees it: field, balls, device.
inline gfx::FramePtr play_frame(const std::shared_ptr<const GameState>& s, uint64_t tick, double aspect = 4.0 / 3.0) {
    FrameBuilder b(aspect);
    b.field();
    for (const BallState& ball : s->all_balls()) b.ball(DrawSite::Ball, ball.position);
    b.ball(DrawSite::DeviceBody, s->player.position, 0, 0.004f, 0x2100);
    return b.with(s, tick);
}
} // namespace synthetic
