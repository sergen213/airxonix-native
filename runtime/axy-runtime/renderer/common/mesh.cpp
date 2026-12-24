#include "common/mesh.h"
#include <numeric>

namespace axy::render {
namespace {
using gfx::WorldVertex;
constexpr uint32_t kMaxVertices = 60000;

uint64_t pair_key(uint32_t a, uint32_t b) { return uint64_t(std::min(a, b)) << 32 | std::max(a, b); }
uint64_t directed_key(uint32_t a, uint32_t b) { return uint64_t(a) << 32 | b; }

std::vector<uint32_t> weld(std::span<const WorldVertex> v) {
    Vec3 low = v[0].pos, high = v[0].pos;
    for (const auto& x : v) { low = min(low, x.pos); high = max(high, x.pos); }
    const Vec3 size = high - low;
    const float cell = std::max({size.x, size.y, size.z, 1e-6f}) * 2e-5f;
    std::unordered_map<uint64_t, uint32_t> seen;
    seen.reserve(v.size() * 2);
    std::vector<uint32_t> first(v.size());
    for (uint32_t i = 0; i < v.size(); ++i) {
        const Vec3 p = (v[i].pos - low) * (1 / cell);
        const uint64_t x = uint64_t(p.x + 0.5f), y = uint64_t(p.y + 0.5f), z = uint64_t(p.z + 0.5f);
        first[i] = seen.try_emplace(x | y << 21 | z << 42, i).first->second;
    }
    return first;
}

struct Unions {
    std::vector<uint32_t> parent;
    explicit Unions(size_t n) : parent(n) { std::iota(parent.begin(), parent.end(), 0u); }
    uint32_t find(uint32_t i) { while (parent[i] != i) i = parent[i] = parent[parent[i]]; return i; }
    void join(uint32_t a, uint32_t b) { parent[find(a)] = find(b); }
};

int rounds_for(int smoothing, size_t triangles) {
    switch (smoothing) {
    case 2: return triangles <= 4000 ? 1 : 0;
    case 3: return triangles <= 800 ? 2 : triangles <= 12000 ? 1 : 0;
    case 4: return triangles <= 300 ? 3 : triangles <= 4000 ? 2 : triangles <= 20000 ? 1 : 0;
    default: return 0;
    }
}

Vec3 curved_middle(Vec3 a, Vec3 b, Vec3 na, Vec3 nb) { // middle of the PN triangle's edge curve
    const Vec3 d = b - a;
    Vec3 bulge = (na * dot(d, na) - nb * dot(d, nb)) * -0.125f;
    const float limit = 0.2f * length(d), size = length(bulge);
    if (size > limit) bulge = bulge * (limit / size);
    return (a + b) * 0.5f + bulge;
}
Vec3 curved_normal(Vec3 a, Vec3 b, Vec3 na, Vec3 nb) {
    const Vec3 d = b - a, sum = na + nb;
    const float l = dot(d, d);
    const Vec3 middle = l > 1e-20f ? normalize(sum - d * (2 * dot(d, sum) / l), sum) : normalize(sum);
    return normalize(sum * 0.25f + middle * 0.5f, na);
}
} // namespace

std::shared_ptr<Topology> MeshStore::topology(std::span<const WorldVertex> v, std::span<const uint32_t> indices, uint32_t source, const MeshOptions& o) {
    const uint64_t key = hash_bytes(indices.data(), indices.size_bytes(), uint64_t(source) << 32 ^ uint64_t(o.smoothing) << 60 ^ v.size());
    const auto found = topologies_.find(key);
    if (found != topologies_.end() && found->second->input_vertices == v.size()) {
        Topology& t = *found->second;
        bool same = true;                       // positions that coincided still do
        for (uint32_t i = 0; i < t.welds.size() && same; ++i) {
            if (t.welds[i] == i) continue;
            const Vec3 d = v[i].pos - v[t.welds[i]].pos;
            same = dot(d, d) < 1e-10f;
        }
        if (same) { t.last_used = tick_; return found->second; }
    }
    if (found != topologies_.end()) replaced_.push_back(found->second);
    auto made = std::make_shared<Topology>();
    Topology& t = *made;
    t.input_vertices = uint32_t(v.size());
    t.last_used = t.born = tick_;
    if (o.smoothing == 0) {
        t.indices.assign(indices.begin(), indices.end());
        t.output_vertices = t.input_vertices;
        topologies_.insert_or_assign(key, made);
        return made;
    }
    t.welds = weld(v);
    const auto& w = t.welds;
    std::vector<uint32_t> tri;                  // without degenerate triangles
    tri.reserve(indices.size());
    std::vector<Vec3> face;
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        const uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
        if (w[a] == w[b] || w[b] == w[c] || w[a] == w[c]) continue;
        tri.insert(tri.end(), {a, b, c});
        face.push_back(normalize(cross(v[b].pos - v[a].pos, v[c].pos - v[a].pos), {0, 0, 0}));
    }
    const size_t triangles = face.size();

    // An edge is smooth when two faces share it and either the artist gave both sides the same normals or it is flat enough.
    struct Edge { uint32_t face[2], count; };
    std::unordered_map<uint64_t, Edge> edges;
    edges.reserve(tri.size());
    for (uint32_t i = 0; i < tri.size(); ++i) {
        Edge& e = edges[pair_key(w[tri[i]], w[tri[i / 3 * 3 + (i + 1) % 3]])];
        if (e.count < 2) e.face[e.count] = i / 3;
        ++e.count;
    }
    Unions corners(tri.size());
    const auto corner_at = [&](uint32_t f, uint32_t welded) { for (uint32_t k = 0; k < 3; ++k) if (w[tri[f * 3 + k]] == welded) return f * 3 + k; return f * 3; };
    std::unordered_map<uint64_t, bool> smooth;
    smooth.reserve(edges.size());
    for (const auto& [ends, e] : edges) {
        bool s = false;
        if (e.count == 2) {
            const uint32_t a = uint32_t(ends >> 32), b = uint32_t(ends);
            const uint32_t a0 = corner_at(e.face[0], a), a1 = corner_at(e.face[1], a), b0 = corner_at(e.face[0], b), b1 = corner_at(e.face[1], b);
            const float bend = dot(face[e.face[0]], face[e.face[1]]);
            const bool same_normals = dot(v[tri[a0]].normal, v[tri[a1]].normal) > 0.9f && dot(v[tri[b0]].normal, v[tri[b1]].normal) > 0.9f;
            s = bend > 0.8f || (same_normals && bend > 0.2f);
            if (s) { corners.join(a0, a1); corners.join(b0, b1); }
        }
        smooth[ends] = s;
    }

    std::vector<uint32_t> group_of(tri.size(), kNowhere), order(tri.size());
    uint32_t groups = 0;
    for (uint32_t i = 0; i < tri.size(); ++i) { uint32_t& g = group_of[corners.find(i)]; if (g == kNowhere) g = groups++; }
    std::vector<uint32_t> group(tri.size());
    for (uint32_t i = 0; i < tri.size(); ++i) group[i] = group_of[corners.find(i)];
    std::iota(order.begin(), order.end(), 0u);
    std::ranges::stable_sort(order, {}, [&](uint32_t i) { return group[i]; });
    t.group_end.assign(groups, 0);
    for (uint32_t i : order) {
        const uint32_t f = i / 3, k = i % 3;
        const Vec3 p = v[tri[i]].pos, e0 = normalize(v[tri[f * 3 + (k + 1) % 3]].pos - p, {1, 0, 0}), e1 = normalize(v[tri[f * 3 + (k + 2) % 3]].pos - p, {1, 0, 0});
        t.corners.push_back({tri[i], std::acos(std::clamp(dot(e0, e1), -1.f, 1.f)) + 1e-3f});
        t.group_end[group[i]] = uint32_t(t.corners.size());
    }
    std::unordered_map<uint64_t, uint32_t> base;
    std::vector<uint32_t> out(tri.size()), welded; // welded position of every output vertex
    for (uint32_t i = 0; i < tri.size(); ++i) {
        const auto [at, fresh] = base.try_emplace(uint64_t(tri[i]) << 32 | group[i], uint32_t(t.base.size()));
        if (fresh) { t.base.push_back({tri[i], group[i]}); welded.push_back(w[tri[i]]); }
        out[i] = at->second;
    }

    uint32_t next_weld = t.input_vertices;
    for (int round = rounds_for(o.smoothing, triangles); round > 0; --round) {
        if (t.base.size() + t.mids.size() + out.size() > kMaxVertices) break;
        std::unordered_map<uint64_t, uint32_t> mid, mid_weld;
        std::unordered_map<uint64_t, bool> next_smooth;
        std::vector<uint32_t> finer;
        finer.reserve(out.size() * 4);
        for (uint32_t i = 0; i < out.size(); i += 3) {
            uint32_t m[3], mw[3];
            for (uint32_t k = 0; k < 3; ++k) {
                uint32_t a = out[i + k], b = out[i + (k + 1) % 3];
                if (welded[a] > welded[b]) std::swap(a, b); // both sides of an edge compute exactly the same point
                const uint64_t edge = pair_key(welded[a], welded[b]);
                const bool s = smooth.at(edge);
                const auto [wat, wfresh] = mid_weld.try_emplace(edge, next_weld);
                if (wfresh) ++next_weld;
                mw[k] = wat->second;
                const auto [at, fresh] = mid.try_emplace(directed_key(a, b), uint32_t(t.base.size() + t.mids.size()));
                if (fresh) { t.mids.push_back({a, b, s}); welded.push_back(mw[k]); }
                m[k] = at->second;
                next_smooth[pair_key(welded[a], mw[k])] = s;
                next_smooth[pair_key(mw[k], welded[b])] = s;
            }
            for (uint32_t k = 0; k < 3; ++k) next_smooth[pair_key(mw[k], mw[(k + 1) % 3])] = true;
            finer.insert(finer.end(), {out[i], m[0], m[2], m[0], out[i + 1], m[1], m[2], m[1], out[i + 2], m[0], m[1], m[2]});
        }
        smooth = std::move(next_smooth);
        out = std::move(finer);
    }
    t.output_vertices = uint32_t(t.base.size() + t.mids.size());
    t.indices = std::move(out);
    topologies_.insert_or_assign(key, made);
    return made;
}

void MeshStore::evaluate(const Topology& t, std::span<const WorldVertex> v, const FittedLight& l, bool lit, Mesh& m) {
    const auto falloff = [&](const WorldVertex& x) {
        if (!lit) return 1.f;
        const float expected = l.ambient + l.strength * std::max(dot(x.normal, l.toward_light), 0.f);
        return std::clamp(x.light / std::max(expected, 0.05f), 0.f, 1.25f);
    };
    m.vertices.clear();
    m.vertices.reserve(t.output_vertices);
    m.low = m.high = v[0].pos;
    const auto emit = [&](Vec3 p, Vec3 n, float tu, float tv, float light, float k) {
        m.low = min(m.low, p); m.high = max(m.high, p);
        m.vertices.push_back({p, pack_octahedral(n), tu, tv, pack_half2(light, k), 0});
    };
    if (t.base.empty()) {
        for (const WorldVertex& x : v) emit(x.pos, x.normal, x.u, x.v, x.light, falloff(x));
        return;
    }
    groups_.clear();
    for (uint32_t g = 0, c = 0; g < t.group_end.size(); ++g) {
        Vec3 sum;
        const Vec3 first = v[t.corners[c].vertex].normal;
        for (; c < t.group_end[g]; ++c) sum = sum + v[t.corners[c].vertex].normal * t.corners[c].weight;
        groups_.push_back(normalize(sum, first));
    }
    wide_.clear();
    wide_.reserve(t.output_vertices);
    for (const auto& b : t.base) { const WorldVertex& x = v[b.vertex]; wide_.push_back({v[t.welds[b.vertex]].pos, groups_[b.group], x.u, x.v, x.light, falloff(x)}); }
    for (const auto& e : t.mids) {
        const Wide a = wide_[e.a], b = wide_[e.b];
        wide_.push_back({e.curved ? curved_middle(a.pos, b.pos, a.normal, b.normal) : (a.pos + b.pos) * 0.5f,
                         e.curved ? curved_normal(a.pos, b.pos, a.normal, b.normal) : normalize(a.normal + b.normal, a.normal),
                         (a.u + b.u) * 0.5f, (a.v + b.v) * 0.5f, (a.light + b.light) * 0.5f, (a.falloff + b.falloff) * 0.5f});
    }
    for (const Wide& x : wide_) emit(x.pos, x.normal, x.u, x.v, x.light, x.falloff);
}

// A dropped mesh whose memory fits. Taking any of them would let each one grow to the size of the largest mesh ever drawn.
std::unique_ptr<Mesh> MeshStore::recycled(size_t vertices) {
    size_t best = free_.size(), best_size = 0;
    for (size_t i = 0; i < free_.size(); ++i) {
        const size_t size = free_[i]->vertices.capacity();
        const bool fits = size >= vertices && size <= 2 * vertices + 64;
        if (fits ? best_size == 0 || size < best_size : size == 0 && best == free_.size()) { best = i; best_size = size; }
    }
    if (best == free_.size()) return std::make_unique<Mesh>();
    std::swap(free_[best], free_.back());
    std::unique_ptr<Mesh> mesh = std::move(free_.back());
    free_.pop_back();
    return mesh;
}

Mesh* MeshStore::acquire(std::span<const WorldVertex> v, std::span<const uint32_t> indices, uint32_t source, const MeshOptions& o, const FittedLight& l, bool lit) {
    if (v.empty() || indices.size() < 3) return nullptr;
    const auto rounded = [](float x) { return uint64_t(uint32_t(int32_t(std::lround(x * 500)))); };
    uint64_t seed = uint64_t(o.smoothing) << 8 | uint64_t(lit);
    if (lit) for (float x : {l.toward_light.x, l.toward_light.y, l.toward_light.z, l.strength, l.ambient}) seed = seed * 0x100000001b3ull ^ rounded(x);
    const uint64_t hash = hash_bytes(v.data(), v.size_bytes(), hash_bytes(indices.data(), indices.size_bytes(), seed));
    if (const auto it = by_hash_.find(hash); it != by_hash_.end()) { touch(*it->second); return it->second; }
    std::shared_ptr<Topology> connectivity = topology(v, indices, source, o);
    std::unique_ptr<Mesh> made = recycled(connectivity->output_vertices);
    made->topology = std::move(connectivity);
    made->hash = hash;
    made->born = tick_;
    made->first_vertex = kNowhere;
    evaluate(*made->topology, v, l, lit, *made);
    touch(*made);
    Mesh* m = made.get();
    live_.push_back(std::move(made));
    by_hash_[hash] = m;
    return m;
}

void MeshStore::forget_uploads() {
    for (auto& m : live_) m->first_vertex = kNowhere;
    for (auto& t : topologies_) t.second->first_index = kNowhere;
    for (auto& t : replaced_) t->first_index = kNowhere;
}
} // namespace axy::render
