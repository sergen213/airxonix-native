#pragma once
// Collects the frame under construction. Guest main thread only.
#include <memory>
#include "gfx/frame.h"

namespace axy::gfx {
class Recorder {
public:
    // The frame being built. Never null.
    Frame& frame() { return *frame_; }
    void clear(const ClearOp&);
    void draw_tl(const TlVertex* vertices, uint32_t vertex_count, const uint16_t* indices, uint32_t index_count, const State&);
    // Reserves a world draw; the caller appends vertices and indices to the frame and fills the ranges.
    WorldDraw& begin_world(Kind, uint32_t source, const State&);
    void end_world();                                   // TL draws recorded in between belong to the world draw
    void set_size(int w, int h) { width_ = w; height_ = h; }
    std::shared_ptr<Frame> finish();                    // hands the frame out and starts the next one
private:
    std::shared_ptr<Frame> frame_ = std::make_shared<Frame>();
    std::vector<std::pair<uint32_t, uint32_t>> seen_;   // source -> count
    int32_t open_world_ = -1;
    int width_ = 640, height_ = 480;
};
Recorder& recorder();
} // namespace axy::gfx
