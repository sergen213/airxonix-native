#include "common/prepare.h"
#include <array>

namespace axy::render {
namespace {
using gfx::Frame, gfx::Kind, gfx::WorldDraw, gfx::WorldVertex, gfx::Camera;
constexpr uint8_t kAlways = 8;

std::span<const WorldVertex> vertices_of(const Frame& f, const WorldDraw& d) { return {f.world_vertices.data() + d.first_vertex, d.vertex_count}; }
std::span<const uint32_t> indices_of(const Frame& f, const WorldDraw& d) { return {f.world_indices.data() + d.first_index, d.index_count}; }

struct Shape { Vec3 low, high; float light_low, light_high; };
Shape shape_of(std::span<const WorldVertex> v) {
    Shape s{v[0].pos, v[0].pos, v[0].light, v[0].light};
    for (const auto& x : v) { s.low = min(s.low, x.pos); s.high = max(s.high, x.pos); s.light_low = std::min(s.light_low, x.light); s.light_high = std::max(s.light_high, x.light); }
    return s;
}
bool flat(std::span<const WorldVertex> v) {
    for (const auto& x : v) if (std::fabs(x.pos.y - v[0].pos.y) > 1e-6f) return false;
    return true;
}
bool same_view(const Camera& a, const Camera& b) {
    const auto near = [](Vec3 x, Vec3 y) { const Vec3 d = x - y; return dot(d, d) < 1e-8f; };
    return near(a.right, b.right) && near(a.down, b.down) && near(a.forward, b.forward) && std::fabs(a.tan_x - b.tan_x) < 1e-4f && std::fabs(a.tan_y - b.tan_y) < 1e-4f;
}

struct Quaternion { float x, y, z, w; };
Quaternion to_quaternion(Vec3 r, Vec3 u, Vec3 f) { // rows of a rotation matrix
    const float trace = r.x + u.y + f.z;
    Quaternion q;
    if (trace > 0) { const float s = std::sqrt(trace + 1) * 2; q = {(u.z - f.y) / s, (f.x - r.z) / s, (r.y - u.x) / s, s / 4}; }
    else if (r.x > u.y && r.x > f.z) { const float s = std::sqrt(1 + r.x - u.y - f.z) * 2; q = {s / 4, (u.x + r.y) / s, (f.x + r.z) / s, (u.z - f.y) / s}; }
    else if (u.y > f.z) { const float s = std::sqrt(1 + u.y - r.x - f.z) * 2; q = {(u.x + r.y) / s, s / 4, (f.y + u.z) / s, (f.x - r.z) / s}; }
    else { const float s = std::sqrt(1 + f.z - r.x - u.y) * 2; q = {(f.x + r.z) / s, (f.y + u.z) / s, s / 4, (r.y - u.x) / s}; }
    return q;
}

// Least squares for light = ambient + strength * dot(normal, direction) over the vertices that face the light.
bool solve_light(std::span<const WorldVertex> v, FittedLight& out) {
    float low = 1e9f;
    for (const auto& x : v) low = std::min(low, x.light);
    double a[4][5]{};
    int n = 0;
    for (const auto& x : v) {
        if (x.light < low + 0.02f) continue;
        const double row[5] = {x.normal.x, x.normal.y, x.normal.z, 1, x.light};
        for (int i = 0; i < 4; ++i) for (int j = 0; j < 5; ++j) a[i][j] += row[i] * row[j];
        ++n;
    }
    if (n < 9) return false;
    for (int i = 0; i < 4; ++i) {
        int p = i;
        for (int r = i; r < 4; ++r) if (std::fabs(a[r][i]) > std::fabs(a[p][i])) p = r;
        if (std::fabs(a[p][i]) < 1e-5) return false;
        std::swap(a[i], a[p]);
        for (int r = 0; r < 4; ++r) if (r != i) { const double k = a[r][i] / a[i][i]; for (int c = i; c < 5; ++c) a[r][c] -= k * a[i][c]; }
    }
    const Vec3 d{float(a[0][4] / a[0][0]), float(a[1][4] / a[1][1]), float(a[2][4] / a[2][2])};
    out.strength = length(d);
    out.ambient = float(a[3][4] / a[3][3]);
    if (out.strength < 0.05f || out.strength > 2 || out.ambient < -0.01f || out.ambient > 1) return false;
    out.toward_light = d * (1 / out.strength);
    return true;
}
float light_error(std::span<const WorldVertex> v, const FittedLight& l) {
    float worst = 0;
    for (const auto& x : v) worst = std::max(worst, std::fabs(l.ambient + l.strength * std::max(dot(x.normal, l.toward_light), 0.f) - x.light));
    return worst;
}
uint64_t identity_of(const WorldDraw& d) { return uint64_t(d.source) << 32 | uint64_t(d.occurrence & 0xffff) << 8 | uint64_t(d.camera & 63) << 2 | uint64_t(d.kind); }
} // namespace

FittedLight fit_light(const Frame& f, uint32_t camera, const FittedLight& hint, const FittedLight& fallback) {
    int tried = 0;
    for (const WorldDraw& d : f.world_draws) {
        if (!d.lit || d.kind != Kind::Object || d.camera != camera || d.vertex_count < 16 || d.state.z_func == kAlways) continue;
        const auto v = vertices_of(f, d);
        if (light_error(v, hint) < 0.004f) return hint;
        FittedLight l;
        if (solve_light(v, l) && light_error(v, l) < 0.004f) return l;
        if (++tried == 24) break;
    }
    return fallback;
}

void classify(const Frame& f, std::vector<SurfaceTag>& tags) {
    tags.assign(f.world_draws.size(), {});
    int ground = -1;
    float ground_size = 0;
    for (size_t i = 0; i < f.world_draws.size(); ++i) {
        const WorldDraw& d = f.world_draws[i];
        if (d.camera == f.world_draws[0].camera && d.kind != Kind::Particles && d.vertex_count > 2 && !d.state.blend && d.state.z_func == kAlways) {
            const Shape s = shape_of(vertices_of(f, d));
            const float size = std::max(s.high.x - s.low.x, s.high.z - s.low.z);
            if (!flat(vertices_of(f, d))) { tags[i].surface = Surface::Backdrop; continue; }
            if (size > ground_size) { ground = int(i); ground_size = size; }
        }
    }
    for (size_t i = 0; i < f.world_draws.size(); ++i) {
        const WorldDraw& d = f.world_draws[i];
        const Camera& c = f.cameras[d.camera];
        tags[i].interface = d.camera != f.world_draws[0].camera && !same_view(c, f.cameras[f.world_draws[0].camera]);
        if (int(i) == ground) tags[i].surface = Surface::Ground;
        if (d.state.blend || d.kind == Kind::Particles) tags[i].surface = Surface::Glow;
        else if (ground >= 0 && int(i) > ground && d.vertex_count > 2 && !tags[i].interface && d.state.texture == f.world_draws[size_t(ground)].state.texture && flat(vertices_of(f, d))) {
            // Drawn shadows are dark flat copies of the ground.
            const float limit = 0.55f * shape_of(vertices_of(f, f.world_draws[size_t(ground)])).light_high;
            tags[i].surface = shape_of(vertices_of(f, d)).light_high < limit ? Surface::Shadow : Surface::Ground;
        }
    }
}

Camera interpolate(const Camera& a, const Camera& b, float t) {
    if (t >= 1 || a == b) return b;
    Camera c = b;
    c.position = lerp(a.position, b.position, t);
    c.tan_x = a.tan_x + (b.tan_x - a.tan_x) * t;
    c.tan_y = a.tan_y + (b.tan_y - a.tan_y) * t;
    if (dot(a.right, b.right) > 0.99999f && dot(a.down, b.down) > 0.99999f) { // no angle worth a slerp
        c.forward = normalize(lerp(a.forward, b.forward, t), b.forward);
        c.right = lerp(a.right, b.right, t);
        c.right = normalize(c.right - c.forward * dot(c.right, c.forward), b.right);
        const Vec3 down = lerp(a.down, b.down, t);
        c.down = normalize(down - c.forward * dot(down, c.forward) - c.right * dot(down, c.right), b.down);
        return c;
    }
    const auto quaternion = [](const Camera& k) { return to_quaternion(k.right, k.down * -1.f, k.forward); }; // with "up" the basis is left- or right-handed as stored
    const bool mirrored = dot(cross(b.right, b.down * -1.f), b.forward) < 0;
    const auto fixed = [&](Camera k) { if (mirrored) k.forward = k.forward * -1.f; return quaternion(k); };
    Quaternion p = fixed(a), q = fixed(b);
    float cosine = p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w;
    if (cosine < 0) { q = {-q.x, -q.y, -q.z, -q.w}; cosine = -cosine; }
    float wa = 1 - t, wb = t;
    if (cosine < 0.9999f) { const float angle = std::acos(cosine), s = std::sin(angle); wa = std::sin((1 - t) * angle) / s; wb = std::sin(t * angle) / s; }
    Quaternion r{p.x * wa + q.x * wb, p.y * wa + q.y * wb, p.z * wa + q.z * wb, p.w * wa + q.w * wb};
    const float l = 1 / std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
    r = {r.x * l, r.y * l, r.z * l, r.w * l};
    c.right = {1 - 2 * (r.y * r.y + r.z * r.z), 2 * (r.x * r.y + r.z * r.w), 2 * (r.x * r.z - r.y * r.w)};
    c.down = Vec3{2 * (r.x * r.y - r.z * r.w), 1 - 2 * (r.x * r.x + r.z * r.z), 2 * (r.y * r.z + r.x * r.w)} * -1.f;
    c.forward = {2 * (r.x * r.z + r.y * r.w), 2 * (r.y * r.z - r.x * r.w), 1 - 2 * (r.x * r.x + r.y * r.y)};
    if (mirrored) c.forward = c.forward * -1.f;
    return c;
}

Bounds bounds_of(const Pose& p) {
    Bounds b{p.current->low, p.current->high};
    if (p.previous && p.previous != p.current) b = {lerp(p.previous->low, b.low, p.mix), lerp(p.previous->high, b.high, p.mix)};
    return {b.low + p.origin, b.high + p.origin};
}

void Preparer::process(FrameData& data, const gfx::FramePtr& frame, int smoothing, std::span<const uint32_t> hidden) {
    const Frame& f = *frame;
    data.frame = frame;
    data.smoothing = smoothing;
    data.hidden.assign(hidden.begin(), hidden.end());
    data.batches.clear();
    data.batch_of.assign(f.world_draws.size(), 0);
    const FittedLight given{normalize(f.light.toward * -1.f), f.light.strength, f.light.ambient};
    data.lights.resize(f.cameras.size());
    for (uint32_t c = 0; c < f.cameras.size(); ++c) data.lights[c] = fit_light(f, c, c < now_.lights.size() ? now_.lights[c] : given, given);

    hidden_.assign(f.world_draws.size(), 0);
    for (uint32_t h : hidden) if (h < hidden_.size()) hidden_[h] = 1;
    const auto continues = [&](const WorldDraw& a, const WorldDraw& b) {
        if (a.source != b.source || a.kind != Kind::Object || b.kind != Kind::Object || !(a.state == b.state) || !(a.origin == b.origin) ||
            !(a.rgb == b.rgb) || a.lit != b.lit || a.camera != b.camera || a.vertex_count < 3 || b.vertex_count < 3) return false;
        const auto va = vertices_of(f, a), vb = vertices_of(f, b);
        for (int k = 0; k < 3; ++k) if (std::ranges::find(va, vb[size_t(k)].pos, &WorldVertex::pos) == va.end()) return false;
        return true;
    };
    for (uint32_t i = 0; i < f.world_draws.size(); ++i) {
        const WorldDraw& d = f.world_draws[i];
        if (smoothing > 0 && i && !hidden_[i] && !hidden_[i - 1] && d.vertex_count && !std::ranges::equal(vertices_of(f, f.world_draws[i - 1]), vertices_of(f, d), {}, &WorldVertex::pos, &WorldVertex::pos) &&
            continues(f.world_draws[i - 1], d)) ++data.batches.back().count;
        else data.batches.push_back({i, 1, 0, nullptr});
        data.batches.back().vertices += d.vertex_count;
        data.batch_of[i] = uint32_t(data.batches.size() - 1);
    }
    for (Batch& b : data.batches) {
        const WorldDraw& d = f.world_draws[b.draw];
        if (hidden_[b.draw] || d.kind == Kind::Particles || !d.vertex_count) continue;
        MeshOptions o{d.kind == Kind::Object && !(d.state.z_func == kAlways && d.camera == 0) && !flat(vertices_of(f, d)) ? smoothing : 0};
        if (b.count == 1) { b.mesh = store_.acquire(vertices_of(f, d), indices_of(f, d), d.source, o, data.lights[d.camera], d.lit); continue; }
        merged_vertices_.clear(); merged_indices_.clear();
        for (uint32_t k = b.draw; k < b.draw + b.count; ++k) {
            const WorldDraw& part = f.world_draws[k];
            const uint32_t shift = uint32_t(merged_vertices_.size());
            const auto v = vertices_of(f, part);
            merged_vertices_.insert(merged_vertices_.end(), v.begin(), v.end());
            for (uint32_t x : indices_of(f, part)) merged_indices_.push_back(x + shift);
        }
        b.mesh = store_.acquire(merged_vertices_, merged_indices_, d.source, o, data.lights[d.camera], d.lit);
    }
}

const Preparer::Batch* Preparer::match(const Batch& b, float teleport) const {
    const Frame& from = *before_.frame;
    const WorldDraw& d = now_.frame->world_draws[b.draw];
    const auto fits = [&](const Batch& c) {
        const WorldDraw& o = from.world_draws[c.draw];
        if (o.source != d.source || o.kind != d.kind || c.vertices != b.vertices || o.camera != d.camera) return false;
        Vec3 moved = d.origin - o.origin;
        if (b.mesh) {
            if (!c.mesh || c.mesh->topology != b.mesh->topology) return false;
            if (dot(moved, moved) < 1e-14f) moved = (b.mesh->low + b.mesh->high - c.mesh->low - c.mesh->high) * 0.5f;
        }
        return dot(moved, moved) <= teleport * teleport;
    };
    // The same position in the frame first, then any other instance of the mesh nearby: eating one item renumbers the rest.
    const size_t at = size_t(&b - now_.batches.data());
    if (at < before_.batches.size()) {
        const Batch& c = before_.batches[at];
        if (from.world_draws[c.draw].source == d.source && from.world_draws[c.draw].occurrence == d.occurrence && fits(c)) return &c;
    }
    const Batch* same = nullptr;
    const Batch* nearest = nullptr;
    float distance = 1e9f;
    for (const Batch& c : before_.batches) {
        const WorldDraw& o = from.world_draws[c.draw];
        if (o.source != d.source || !fits(c)) continue;
        if (o.occurrence == d.occurrence) same = &c;
        if (const float l = length(o.origin - d.origin); l < distance) { distance = l; nearest = &c; }
    }
    return same && length(from.world_draws[same->draw].origin - d.origin) <= distance + 1e-6f ? same : nearest;
}

const Prepared& Preparer::prepare(const Scene& scene, const PrepareOptions& o) {
    const Frame& f = *scene.current;
    std::swap(out_.cameras, out_.last_cameras);
    const uint32_t last_scene_camera = out_.scene_camera;
    out_.draws.clear(); out_.order.clear(); out_.particles.clear(); out_.cameras.clear(); out_.lights.clear();
    out_.has_scene = false;
    const int smoothing = o.enhanced ? int(o.geometry) : 0;

    if (now_.frame != scene.current || now_.smoothing != smoothing || now_.hidden != scene.hidden) {
        if (now_.frame != scene.current) std::swap(now_, before_);
        process(now_, scene.current, smoothing, scene.hidden);
    }
    const bool blend = o.smooth && scene.previous && scene.alpha < 1 && !f.discontinuity && scene.previous != scene.current;
    if (blend && (before_.frame != scene.previous || before_.smoothing != smoothing)) process(before_, scene.previous, smoothing, {});
    for (FrameData* d : {&now_, &before_}) for (Batch& b : d->batches) if (b.mesh) store_.touch(*b.mesh);

    const float alpha = std::clamp(scene.alpha, 0.f, 1.f);
    const float teleport = scene.teleport_distance;
    if (scene.surfaces.size() == f.world_draws.size()) tags_ = scene.surfaces;
    else classify(f, tags_);

    // Cameras
    bool cut = f.discontinuity;
    for (uint32_t c = 0; c < f.cameras.size(); ++c) {
        const bool pair = blend && f.cameras.size() == scene.previous->cameras.size();
        const Camera& to = f.cameras[c];
        if (pair && length(to.position - scene.previous->cameras[c].position) <= teleport && dot(to.forward, scene.previous->cameras[c].forward) > 0.8f)
            out_.cameras.push_back(interpolate(scene.previous->cameras[c], to, alpha));
        else out_.cameras.push_back(to);
        FittedLight l = now_.lights[c];
        if (pair && c < before_.lights.size() && dot(l.toward_light, before_.lights[c].toward_light) > 0.8f) {
            const FittedLight& p = before_.lights[c];
            l = {normalize(lerp(p.toward_light, l.toward_light, alpha)), p.strength + (l.strength - p.strength) * alpha, p.ambient + (l.ambient - p.ambient) * alpha};
        }
        out_.lights.push_back(l);
    }
    out_.scene_camera = 0;
    for (size_t i = 0; i < f.world_draws.size(); ++i) if (!tags_[i].interface) { out_.scene_camera = f.world_draws[i].camera; out_.has_scene = true; break; }
    if (!out_.has_scene) for (const auto& m : scene.meshes) if (m.camera < f.cameras.size()) { out_.scene_camera = m.camera; out_.has_scene = true; break; }

    // Draws, one per batch
    const auto world_item = [&](const PreparedDraw& d) { out_.order.push_back({Item::World, uint32_t(out_.draws.size())}); out_.draws.push_back(d); };
    const auto place = [&](PreparedDraw& d) {       // brings content seen through a parallel camera into the main camera's space
        if (!o.enhanced || d.interface || d.camera == out_.scene_camera) return;
        const Camera &main = out_.cameras[out_.scene_camera], &own = out_.cameras[d.camera];
        if (!same_view(main, own)) { d.interface = true; return; }
        d.now.origin = d.now.origin + main.position - own.position;
        d.camera = out_.scene_camera;
    };
    const auto add_batch = [&](const Batch& b) {
        const WorldDraw& w = f.world_draws[b.draw];
        PreparedDraw d;
        d.rgb = w.rgb; d.state = w.state; d.lit = w.lit; d.camera = w.camera; d.identity = identity_of(w);
        const SurfaceTag& tag = tags_[b.draw];
        d.surface = tag.surface; d.interface = tag.interface; d.polish = tag.polish; d.glow = tag.glow;
        d.backdrop = !d.interface && !w.state.blend && (d.surface == Surface::Backdrop || d.surface == Surface::Water || (w.state.z_func == kAlways && (d.surface == Surface::Generic || d.surface == Surface::Ground || d.surface == Surface::Shadow)));
        d.now = {b.mesh, b.mesh, 1, w.origin};
        const Batch* from = blend ? match(b, teleport) : nullptr;
        if (from) {
            const WorldDraw& p = scene.previous->world_draws[from->draw];
            d.now.origin = lerp(p.origin, w.origin, alpha);
            d.rgb = lerp(p.rgb, w.rgb, alpha);
            if (b.mesh != from->mesh) { d.now.previous = from->mesh; d.now.mix = alpha; }
        }
        for (const Scene::Placed& x : scene.placed) if (x.draw == b.draw) d.now.origin = x.origin;
        if (w.kind == Kind::Particles) {
            place(d);
            d.first_particle = uint32_t(out_.particles.size());
            d.particles = w.vertex_count;
            const Vec3 shift = d.now.origin;
            for (uint32_t i = 0; i < w.vertex_count; ++i) {
                Vec3 p = f.world_vertices[w.first_vertex + i].pos;
                if (from) {
                    const Vec3 q = scene.previous->world_vertices[scene.previous->world_draws[from->draw].first_vertex + i].pos;
                    if (length(p - q) < teleport * 0.33f) p = lerp(q, p, alpha);
                }
                out_.particles.push_back({p + shift, w.size, w.u0, w.v0, w.u1, w.v1, d.rgb, w.state.texture});
            }
        } else if (!b.mesh) return;
        else place(d);
        world_item(d);
    };
    const auto add_meshes = [&] {
        for (uint32_t i = 0; i < scene.meshes.size(); ++i) {
            const Scene::Mesh& m = scene.meshes[i];
            if (m.vertices.empty() || m.camera >= f.cameras.size()) continue;
            Mesh* mesh = store_.acquire(m.vertices, m.indices, 0xfff00000u + i, {}, now_.lights[m.camera], true);
            if (!mesh) continue;
            PreparedDraw d;
            d.now = {mesh, mesh, 1, {}};
            d.rgb = m.rgb; d.surface = m.surface; d.camera = m.camera; d.state.texture = m.texture; d.polish = m.polish; d.glow = m.glow;
            d.backdrop = m.surface == Surface::Backdrop || m.surface == Surface::Water;
            if (m.surface == Surface::Glow) { d.state.blend = true; d.state.src_blend = d.state.dst_blend = 2; d.state.z_write = false; } // light adds up over what is behind it
            d.identity = 0xfff00000ull << 32 | i;
            place(d);
            world_item(d);
        }
    };
    bool meshes_added = scene.meshes.empty();
    size_t last_scene = 0;                          // meshes that replace nothing go behind the last scene draw
    if (!meshes_added && scene.hidden.empty())
        for (size_t i = 0; i < f.order.size(); ++i) if (f.order[i].type == gfx::OrderItem::World && !tags_[f.order[i].index].interface) last_scene = i + 1;
    for (size_t i = 0; i < f.order.size(); ++i) {
        const gfx::OrderItem& item = f.order[i];
        if (!meshes_added && scene.hidden.empty() && i == last_scene) { add_meshes(); meshes_added = true; }
        if (item.type == gfx::OrderItem::Clear) { out_.order.push_back({Item::Clear, item.index}); continue; }
        if (item.type == gfx::OrderItem::Tl) { if (f.tl_draws[item.index].world < 0) out_.order.push_back({Item::Tl, item.index}); continue; }
        if (std::ranges::find(scene.hidden, item.index) != scene.hidden.end()) {
            if (!meshes_added) { add_meshes(); meshes_added = true; }
            continue;
        }
        const Batch& b = now_.batches[now_.batch_of[item.index]];
        if (b.draw == item.index) add_batch(b);
    }
    if (!meshes_added) add_meshes();

    // What the previous picture showed, for motion vectors.
    uint32_t kept = 0, movable = 0;
    next_last_.clear();
    for (PreparedDraw& d : out_.draws) {
        d.last = d.now;
        const auto at = std::ranges::lower_bound(last_, d.identity, {}, &std::pair<uint64_t, Pose>::first);
        if (at != last_.end() && at->first == d.identity && d.now.current && at->second.current && at->second.current->topology == d.now.current->topology &&
            length(at->second.origin - d.now.origin) <= teleport) { d.last = at->second; ++kept; }
        movable += d.now.current != nullptr;
        next_last_.emplace_back(d.identity, d.now);
        for (const Mesh* m : {d.last.current, d.last.previous}) if (m) store_.touch(*const_cast<Mesh*>(m));
    }
    std::ranges::sort(next_last_, {}, &std::pair<uint64_t, Pose>::first);
    std::swap(last_, next_last_);

    // Another place, another scene or a jump of the camera: the last picture is of no use.
    if (last_scene_camera < out_.last_cameras.size() && out_.scene_camera < out_.cameras.size()) {
        const Camera &was = out_.last_cameras[last_scene_camera], &is = out_.cameras[out_.scene_camera];
        cut |= length(was.position - is.position) > 3 * teleport || dot(was.forward, is.forward) < 0.8f || kept * 3 < movable;
    } else cut = true;
    if (cut || out_.last_cameras.size() != out_.cameras.size()) out_.last_cameras = out_.cameras;

    measure(scene);
    out_.cut = cut;
    return out_;
}

// Bounds, the size of things, and which draws the given spheres stand for.
void Preparer::measure(const Scene& scene) {
    std::array<float, 256> sizes;
    size_t n = 0;
    bool first = true;
    const std::span spheres(scene.spheres.data(), std::min(scene.spheres.size(), kMaxSpheres));
    for (PreparedDraw& d : out_.draws) {
        if (d.interface || d.backdrop || !d.now.current) continue;
        const Bounds b = bounds_of(d.now);
        out_.low = first ? b.low : min(out_.low, b.low);
        out_.high = first ? b.high : max(out_.high, b.high);
        first = false;
        if (d.state.blend) continue;
        const Vec3 s = b.high - b.low, centre = (b.low + b.high) * 0.5f;
        const float smallest = std::min({s.x, s.y, s.z}), largest = std::max({s.x, s.y, s.z});
        d.round = std::ranges::any_of(spheres, [&](const Scene::Sphere& x) { return x.radius > 0 && length(centre - x.centre) < x.radius * 0.35f && smallest > x.radius * 1.4f && largest < x.radius * 2.6f; });
        if (d.lit && smallest > 0 && n < sizes.size()) sizes[n++] = s.x + s.y + s.z - smallest - largest;
    }
    if (first) { out_.low = {}; out_.high = {}; }
    out_.object_size = scene.object_size;
    if (scene.object_size > 0 || !n) return;
    std::nth_element(sizes.begin(), sizes.begin() + ptrdiff_t(n * 3 / 4), sizes.begin() + ptrdiff_t(n));
    out_.object_size = std::max(sizes[n * 3 / 4], 1e-6f);
}
} // namespace axy::render
