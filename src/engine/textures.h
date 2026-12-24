#pragma once
// The texture pages. Pictures are pasted into pages of 5-6-5 pixels, then all pages are published at once.
#include <array>
#include <cstdint>
#include <span>
#include <vector>
#include "gfx/frame.h"

namespace airxonix::reference { struct EngineAccess; }
namespace airxonix::engine {
enum class Page : uint8_t { Floor = 0, Background = 1, Filled = 2, Atlas = 3, Characters = 4 };
inline constexpr int kPages = 5;                    // the last one only in the translated Milka editions

struct PictureView { int width = 0, height = 0; std::span<const uint16_t> pixels; };
constexpr uint32_t picture_tag(const char (&t)[5]) { return uint32_t(uint8_t(t[0])) << 24 | uint32_t(uint8_t(t[1])) << 16 | uint32_t(uint8_t(t[2])) << 8 | uint8_t(t[3]); }

class TexturePages {
public:
    TexturePages();                                       // CreateTextures: four black pages, 64 x 64 and the atlas of 256 x 256
    void set_size(Page, int width, int height);
    void paste(Page, int x, int y, const PictureView&);   // one entry of LoadTextureImages; nothing is cleared
    void publish();                                       // UploadTextures; then hand them to the canvas: Canvas::set_textures
    const std::vector<axy::gfx::Texture>& published() const { return published_; } // the index is the page
private:
    friend struct airxonix::reference::EngineAccess;
    struct Image { int width = 0, height = 0; std::vector<uint16_t> pixels; bool changed = true; };
    std::array<Image, kPages> pages_;
    std::vector<axy::gfx::Texture> published_;            // pixels are shared, copies are cheap
};
} // namespace airxonix::engine
