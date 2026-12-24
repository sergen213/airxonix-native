#pragma once
// A small software rasteriser for the transformed half of a Frame. It defines what "Classic" means: the renderers are
// compared against it, and it gives pictures where no GPU exists.
#include <cstdint>
#include <vector>
#include "gfx/frame.h"

namespace axy::gfx {
struct Image { int width = 0, height = 0; std::vector<uint32_t> rgba; }; // 0xAABBGGRR
Image rasterize(const Frame&, int width, int height);
} // namespace axy::gfx
