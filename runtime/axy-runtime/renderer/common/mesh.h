#pragma once
// Turns the engine's small meshes into render meshes: merged smoothing groups, optional curved (PN triangle) subdivision
// without cracks, and the part of the original vertex light that is not explained by the light source ("falloff").
// Meshes are addressed by content, so an object that does not deform is processed and uploaded once.
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>
#include "common/math.h"

namespace axy::render {
struct RenderVertex { Vec3 pos; uint32_t normal; float u, v; uint32_t light; /* half2: original light, falloff */ uint32_t reserved; };
static_assert(sizeof(RenderVertex) == 32);

constexpr uint32_t kNowhere = ~0u;
struct MeshOptions {
    int smoothing = 0;                          // 0 = vertices as they are; 1 = smoothed normals; 2..4 = up to 1..3 subdivisions
    bool operator==(const MeshOptions&) const = default;
};

// How to compute the output vertices from any set of input vertices with the same connectivity.
struct Topology {
    struct Corner { uint32_t vertex; float weight; };
    struct Base { uint32_t vertex, group; };
    struct Mid { uint32_t a, b; bool curved; };
    std::vector<Corner> corners;                // sorted by group
    std::vector<uint32_t> group_end;
    std::vector<Base> base;                     // empty: output = input
    std::vector<Mid> mids;
    std::vector<uint32_t> indices;
    std::vector<uint32_t> welds;                // for every input vertex the first one at the same position
    uint32_t input_vertices = 0, output_vertices = 0;
    uint32_t first_index = kNowhere;            // owned by Geometry
    uint64_t last_used = 0, born = 0;
};

struct Mesh {
    std::shared_ptr<Topology> topology;
    std::vector<RenderVertex> vertices;
    Vec3 low, high;                             // bounds
    uint32_t first_vertex = kNowhere;           // owned by Geometry
    uint64_t last_used = 0, born = 0;
    uint64_t hash = 0;
};

struct FittedLight { Vec3 toward_light{0, 1, 0}; float strength = 0.7f, ambient = 0.3f; };

class MeshStore {
public:
    // The returned mesh stays valid while it is acquired or touched at least once every kKeepNew ticks.
    Mesh* acquire(std::span<const gfx::WorldVertex>, std::span<const uint32_t> indices, uint32_t source, const MeshOptions&, const FittedLight&, bool lit);
    void touch(Mesh& m) { m.last_used = m.topology->last_used = tick_; }
    // Starts a new displayed frame; `released` is called for every mesh and topology that is dropped.
    template <class M, class T> void advance(M&& mesh_released, T&& topology_released) {
        ++tick_;
        for (size_t i = 0; i < live_.size();) {
            Mesh& m = *live_[i];
            if (kept(m)) { ++i; continue; }
            mesh_released(m);
            by_hash_.erase(m.hash);
            m.topology.reset();
            m.last_used = tick_;
            free_.push_back(std::move(live_[i]));
            live_[i] = std::move(live_.back());
            live_.pop_back();
        }
        for (const auto& m : free_) if (m->last_used + kKeep < tick_) m->vertices = {};
        const auto unused = [&](const std::shared_ptr<Topology>& t) {
            if (kept(*t) || t.use_count() > 1) return false;
            topology_released(*t);
            return true;
        };
        std::erase_if(topologies_, [&](auto& t) { return unused(t.second); });
        std::erase_if(replaced_, unused);
    }
    // The backend lost its memory: everything has to be uploaded again.
    void forget_uploads();
    std::span<const std::unique_ptr<Mesh>> live() const { return live_; }
    uint64_t tick() const { return tick_; }
    static constexpr uint64_t kKeepNew = 8, kKeep = 240;

private:
    // What was needed for long is kept for long. A deforming mesh lives for one step only, and so does the index list of a
    // body that changes its length; keeping those would fill the geometry buffers.
    bool kept(const auto& x) const { return x.last_used + std::clamp(x.last_used - x.born, kKeepNew, kKeep) >= tick_; }
    std::shared_ptr<Topology> topology(std::span<const gfx::WorldVertex>, std::span<const uint32_t>, uint32_t source, const MeshOptions&);
    void evaluate(const Topology&, std::span<const gfx::WorldVertex>, const FittedLight&, bool lit, Mesh&);
    std::unique_ptr<Mesh> recycled(size_t vertices);
    std::vector<std::unique_ptr<Mesh>> live_, free_;
    std::unordered_map<uint64_t, Mesh*> by_hash_;
    std::unordered_map<uint64_t, std::shared_ptr<Topology>> topologies_;
    std::vector<std::shared_ptr<Topology>> replaced_; // still drawn, no longer handed out
    std::vector<Vec3> normals_, groups_;        // scratch
    struct Wide { Vec3 pos, normal; float u, v, light, falloff; };
    std::vector<Wide> wide_;
    uint64_t tick_ = 1;
};
} // namespace axy::render
