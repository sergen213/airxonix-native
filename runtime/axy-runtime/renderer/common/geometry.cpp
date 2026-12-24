#include "common/geometry.h"
#include <algorithm>
#include "core/log.h"

namespace axy::render {
namespace { constexpr uint32_t kVertices = 1u << 21, kIndices = 6u << 20; } // 64 MiB and 24 MiB

bool Geometry::init() {
    free_vertices_ = {{0, kVertices}};
    free_indices_ = {{0, kIndices}};
    return device_.make_geometry(size_t(kVertices) * sizeof(RenderVertex), size_t(kIndices) * 4);
}
bool Geometry::take(std::vector<Range>& free, size_t count, uint32_t& first) {
    for (size_t i = 0; i < free.size(); ++i) {
        Range& r = free[i];
        if (r.count < count) continue;
        first = r.first;
        r.first += uint32_t(count);
        r.count -= uint32_t(count);
        if (!r.count) free.erase(free.begin() + ptrdiff_t(i));
        return true;
    }
    if (!warned_) log::error(log::Cat::Renderer, "the geometry buffers are full; some objects are not drawn");
    warned_ = true;
    return false;
}
void Geometry::give(std::vector<Range>& free, Range r) {
    auto next = std::ranges::lower_bound(free, r.first, {}, &Range::first);
    if (next != free.end() && r.first + r.count == next->first) { r.count += next->count; next = free.erase(next); }
    if (next != free.begin() && std::prev(next)->first + std::prev(next)->count == r.first) std::prev(next)->count += r.count;
    else free.insert(next, r);
}
void Geometry::next_frame() {
    ++frame_;
    std::erase_if(dead_, [&](const Dead& d) {
        if (d.frame + kFramesInFlight >= frame_) return false;
        give(d.vertices ? free_vertices_ : free_indices_, d.range);
        return true;
    });
}
void Geometry::upload(MeshStore& store) {
    bool any = false;
    for (const auto& p : store.live()) {
        Mesh& m = *p;
        if (m.last_used != store.tick() || m.first_vertex != kNowhere || m.vertices.empty()) continue;
        Topology& t = *m.topology;
        if (t.first_index == kNowhere) {
            if (t.indices.empty() || !take(free_indices_, t.indices.size(), t.first_index)) continue;
            device_.write_geometry(false, size_t(t.first_index) * 4, t.indices.data(), t.indices.size() * 4);
        }
        if (!take(free_vertices_, m.vertices.size(), m.first_vertex)) continue;
        device_.write_geometry(true, size_t(m.first_vertex) * sizeof(RenderVertex), m.vertices.data(), m.vertices.size() * sizeof(RenderVertex));
        any = true;
    }
    if (any) device_.geometry_written();
}
} // namespace axy::render
