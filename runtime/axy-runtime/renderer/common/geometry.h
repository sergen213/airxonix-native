#pragma once
// Places meshes and index lists in the device's two geometry buffers.
#include "common/device.h"

namespace axy::render {
class Geometry {
public:
    explicit Geometry(Device& device) : device_(device) {}
    bool init();
    void next_frame();                          // gives back ranges that no frame in flight draws any more
    void upload(MeshStore&);
    void release(Mesh& m) { retire(m.first_vertex, m.vertices.size(), true); }
    void release(Topology& t) { retire(t.first_index, t.indices.size(), false); }

private:
    struct Range { uint32_t first, count; };
    struct Dead { uint64_t frame; Range range; bool vertices; };
    bool take(std::vector<Range>& free, size_t count, uint32_t& first);
    static void give(std::vector<Range>& free, Range);
    void retire(uint32_t& first, size_t count, bool vertices) {
        if (first != kNowhere) dead_.push_back({frame_, {first, uint32_t(count)}, vertices});
        first = kNowhere;
    }
    Device& device_;
    std::vector<Range> free_vertices_, free_indices_; // sorted, never adjacent
    std::vector<Dead> dead_;
    uint64_t frame_ = 0;
    bool warned_ = false;
};
} // namespace axy::render
