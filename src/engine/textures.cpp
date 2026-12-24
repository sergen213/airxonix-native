#include "engine/textures.h"
#include <algorithm>
#include <atomic>

namespace airxonix::engine {
namespace {
// Never used twice in a process: a checkpoint that is played again differently must not repeat the version of other contents.
uint64_t next_version() { static std::atomic<uint64_t> version{0}; return ++version; }

uint32_t to_rgba(uint32_t red, uint32_t green, uint32_t blue) {
    const auto widen = [](uint32_t level, uint32_t most) { return (level * 255 + most / 2) / most; };
    return widen(red, 31) | widen(green, 63) << 8 | widen(blue, 31) << 16 | 0xff000000u;
}
uint32_t exact(uint16_t pixel) { return to_rgba(pixel >> 11, pixel >> 5 & 63, pixel & 31); }

// The original's textures are filled by a library (D3DX), which does not copy the pixels as they are. It widens every channel
// to 8 bits by repeating the high bits below, loses the least of that and cuts it off again: dark levels, which have nothing
// to repeat, come out one step darker.
uint32_t as_uploaded(uint16_t pixel) {
    const auto darken = [](uint32_t level, uint32_t first_exact) { return level && level < first_exact ? level - 1 : level; };
    return to_rgba(darken(pixel >> 11, 4), darken(pixel >> 5 & 63, 16), darken(pixel & 31, 4));
}
} // namespace

// 0x405340
TexturePages::TexturePages() {
    for (const Page page : {Page::Floor, Page::Background, Page::Filled}) set_size(page, 64, 64);
    set_size(Page::Atlas, 256, 256);
    publish();
}

void TexturePages::set_size(Page page, int width, int height) {
    pages_[size_t(page)] = {width, height, std::vector<uint16_t>(size_t(width) * size_t(height)), true};
}

// 0x4055b0
void TexturePages::paste(Page page, int x, int y, const PictureView& picture) {
    Image& image = pages_[size_t(page)];
    const int columns = std::min(picture.width, image.width - x), rows = std::min(picture.height, image.height - y);
    if (columns <= 0 || rows <= 0) return;
    for (int row = 0; row < rows; ++row)
        std::copy_n(picture.pixels.begin() + row * picture.width, columns, image.pixels.begin() + (y + row) * image.width + x);
    image.changed = true;
}

// 0x405560
void TexturePages::publish() {
    for (size_t i = 0; i < pages_.size(); ++i) {
        Image& image = pages_[i];
        if (image.pixels.empty() || !image.changed) continue;
        auto pixels = std::make_shared<std::vector<uint32_t>>(image.pixels.size());
        std::ranges::transform(image.pixels, pixels->begin(), as_uploaded);
        pixels->back() = exact(image.pixels.back());        // the only one that the library copies unchanged
        if (published_.size() <= i) published_.resize(i + 1);
        published_[i] = {uint32_t(i + 1), next_version(), image.width, image.height, std::move(pixels)};
        image.changed = false;
    }
}
} // namespace airxonix::engine
