#include "presentation/ball_mesh.h"
#include <span>
#include <unordered_map>
#include "presentation/vectors.h"

namespace airxonix {
namespace {
using gfx::WorldVertex;

// One axis: from `a` with speed `va`, to `b` with speed `vb`, after `time` of `step`.
float along_axis(float a, float va, float b, float vb, float step, float time) {
    const float turned = va - vb;
    if (va * vb < 0) {
        const float turn = (b - vb * step - a) / turned;     // when the two straight lines meet
        if (turn >= 0 && turn <= step) return time < turn ? a + va * time : b - vb * (step - time);
    }
    return mix(a, b, time / step);
}

Attitude attitude_of(Vec3 a, Vec3 b) {                       // of two directions that move with the ball
    Attitude t;
    t.x = normalized(a);
    t.y = normalized(cross(t.x, b), {0, 1, 0});
    t.z = cross(t.x, t.y);
    return t;
}
} // namespace

int ball_subdivisions(render::Level geometry) {
    switch (geometry) {
    case render::Level::Off: return 0;
    case render::Level::Low: return 1;
    case render::Level::Ultra: return 3;
    default: return 2;
    }
}

Vec3 ball_position(const BallState& before, const BallState& now, float step_ms, float alpha) {
    if (alpha >= 1 || step_ms <= 0) return now.position;
    const float reach = (std::max(std::fabs(before.velocity_x), std::fabs(now.velocity_x)) + std::max(std::fabs(before.velocity_z), std::fabs(now.velocity_z))) * step_ms;
    if (before.kind != now.kind || distance_on_ground(before.position, now.position) > reach * 1.5f + kCellSize / 2) return now.position;
    const float time = alpha * step_ms;
    return {along_axis(before.position.x, before.velocity_x, now.position.x, now.velocity_x, step_ms, time), mix(before.position.y, now.position.y, alpha),
            along_axis(before.position.z, before.velocity_z, now.position.z, now.velocity_z, step_ms, time)};
}

const BallMeshes::Shape* BallMeshes::shape_of(const gfx::Frame& f, const gfx::WorldDraw& d, int subdivisions) {
    for (const Shape& s : shapes_) if (s.source == d.source && s.vertex_count == d.vertex_count && s.subdivisions == subdivisions) return &s;
    if (d.vertex_count < 12 || d.index_count < 36) return nullptr;
    const std::span<const WorldVertex> drawn(f.world_vertices.data() + d.first_vertex, d.vertex_count);
    Shape s;
    s.source = d.source; s.vertex_count = d.vertex_count; s.subdivisions = subdivisions;
    for (const WorldVertex& v : drawn) s.radius = std::max(s.radius, length(v.pos));
    for (const WorldVertex& v : drawn) {
        if (length(v.pos) < s.radius * 0.98f) return nullptr;  // not a sphere around its origin
        s.points.push_back({normalized(v.pos), v.u, v.v});
    }
    for (uint32_t i = 1; i < s.points.size(); ++i)              // the pair closest to a right angle is the most exact
        if (std::fabs(dot(s.points[0].direction, s.points[i].direction)) < std::fabs(dot(s.points[0].direction, s.points[s.second].direction))) s.second = i;
    s.attitude = attitude_of(s.points[s.first].direction, s.points[s.second].direction);
    s.indices.assign(f.world_indices.begin() + d.first_index, f.world_indices.begin() + d.first_index + d.index_count);
    for (int round = 0; round < subdivisions; ++round) {
        std::unordered_map<uint64_t, uint32_t> middles;
        const auto middle = [&](uint32_t a, uint32_t b) {
            const auto [it, is_new] = middles.try_emplace(uint64_t(std::min(a, b)) << 32 | std::max(a, b), uint32_t(s.points.size()));
            if (is_new) {
                const Point p = s.points[a], q = s.points[b];
                s.points.push_back({normalized(p.direction + q.direction, p.direction), (p.u + q.u) / 2, (p.v + q.v) / 2});
            }
            return it->second;
        };
        std::vector<uint32_t> finer;
        finer.reserve(s.indices.size() * 4);
        for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
            const uint32_t a = s.indices[i], b = s.indices[i + 1], c = s.indices[i + 2];
            const uint32_t ab = middle(a, b), bc = middle(b, c), ca = middle(c, a);
            for (const uint32_t k : {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca}) finer.push_back(k);
        }
        s.indices = std::move(finer);
    }
    if (shapes_.size() >= 16) shapes_.clear();                  // another run of the game
    return &shapes_.emplace_back(std::move(s));
}

bool BallMeshes::build(const gfx::Frame& current, const gfx::WorldDraw& d, const gfx::Frame* previous, const gfx::WorldDraw* before, float alpha,
                       Vec3 centre, int subdivisions, render::Scene::Mesh& m) {
    const Shape* s = shape_of(current, d, subdivisions);
    if (!s) return false;
    const auto direction = [&](const gfx::Frame& f, const gfx::WorldDraw& w, uint32_t i) { return normalized(f.world_vertices[w.first_vertex + i].pos); };
    Vec3 a = direction(current, d, s->first), b = direction(current, d, s->second);
    if (previous && before && before->source == d.source && before->vertex_count == d.vertex_count) {
        a = mix(direction(*previous, *before, s->first), a, alpha);
        b = mix(direction(*previous, *before, s->second), b, alpha);
    }
    const Attitude now = attitude_of(a, b);
    // Rotation from the attitude of the stored shape to this one, as columns.
    const Vec3 r0 = s->attitude.x, r1 = s->attitude.y, r2 = s->attitude.z;
    const Vec3 x = now.x * r0.x + now.y * r1.x + now.z * r2.x, y = now.x * r0.y + now.y * r1.y + now.z * r2.y, z = now.x * r0.z + now.y * r1.z + now.z * r2.z;
    m.vertices.resize(s->points.size());
    WorldVertex* out = m.vertices.data();
    for (const Point& p : s->points) {
        const Vec3 n = x * p.direction.x + y * p.direction.y + z * p.direction.z;
        *out++ = {centre + n * s->radius, 1, n, p.u, p.v};
    }
    if (m.indices != s->indices) m.indices = s->indices;
    m.camera = d.camera; m.surface = render::Surface::Ball; m.texture = d.state.texture; m.rgb = d.rgb; m.polish = m.glow = 0;
    return true;
}
} // namespace airxonix
