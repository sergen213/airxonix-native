#include "gfx/recorder.h"
#include <algorithm>

namespace axy::gfx {
Recorder& recorder() { static Recorder r; return r; }

void Recorder::clear(const ClearOp& op) {
    frame_->order.push_back({OrderItem::Clear, uint32_t(frame_->clears.size())});
    frame_->clears.push_back(op);
}

void Recorder::draw_tl(const TlVertex* v, uint32_t vertices, const uint16_t* i, uint32_t indices, const State& state) {
    if (!vertices || indices < 3) return;
    Frame& f = *frame_;
    const uint32_t first_vertex = uint32_t(f.tl_vertices.size()), first_index = uint32_t(f.tl_indices.size());
    // Consecutive draws with equal state become one; the engine submits every object separately.
    if (!f.tl_draws.empty() && !f.order.empty() && f.order.back().type == OrderItem::Tl) {
        TlDraw& last = f.tl_draws.back();
        if (last.state == state && last.world == open_world_ && last.first_index + last.index_count == first_index && last.vertex_count + vertices <= 0xffff) {
            const uint32_t shift = last.vertex_count;
            f.tl_vertices.insert(f.tl_vertices.end(), v, v + vertices);
            for (uint32_t k = 0; k < indices; ++k) f.tl_indices.push_back(uint16_t(i[k] + shift));
            last.vertex_count += vertices; last.index_count += indices;
            return;
        }
    }
    f.tl_vertices.insert(f.tl_vertices.end(), v, v + vertices);
    f.tl_indices.insert(f.tl_indices.end(), i, i + indices);
    f.order.push_back({OrderItem::Tl, uint32_t(f.tl_draws.size())});
    f.tl_draws.push_back({first_vertex, vertices, first_index, indices, state, open_world_});
}

WorldDraw& Recorder::begin_world(Kind kind, uint32_t source, const State& state) {
    Frame& f = *frame_;
    auto it = std::ranges::find(seen_, source, &std::pair<uint32_t, uint32_t>::first);
    if (it == seen_.end()) it = seen_.insert(seen_.end(), {source, 0});
    open_world_ = int32_t(f.world_draws.size());
    f.order.push_back({OrderItem::World, uint32_t(open_world_)});
    WorldDraw& d = f.world_draws.emplace_back();
    d.kind = kind; d.source = source; d.state = state; d.occurrence = it->second++;
    d.first_vertex = uint32_t(f.world_vertices.size()); d.first_index = uint32_t(f.world_indices.size());
    return d;
}
void Recorder::end_world() { open_world_ = -1; }

std::shared_ptr<Frame> Recorder::finish() {
    auto done = std::move(frame_);
    done->width = width_; done->height = height_;
    frame_ = std::make_shared<Frame>();
    // Buffers keep the size of the last frame, so a steady scene stops reallocating.
    frame_->order.reserve(done->order.size() + 16);
    frame_->tl_vertices.reserve(done->tl_vertices.size() + 256); frame_->tl_indices.reserve(done->tl_indices.size() + 512);
    frame_->tl_draws.reserve(done->tl_draws.size() + 16);
    frame_->world_vertices.reserve(done->world_vertices.size() + 256); frame_->world_indices.reserve(done->world_indices.size() + 512);
    frame_->world_draws.reserve(done->world_draws.size() + 16);
    frame_->light = done->light;
    seen_.clear();
    open_world_ = -1;
    return done;
}
} // namespace axy::gfx
