#include "app/overlay.h"
#include <SDL3/SDL.h>

namespace airxonix {
namespace { constexpr int kColumns = 16, kRows = 6, kGlyph = 8, kCell = 10; } // one transparent pixel around every glyph
Overlay::Overlay() {
    layer_.atlas_width = kColumns * kCell; layer_.atlas_height = kRows * kCell;
    auto pixels = std::make_shared<std::vector<uint32_t>>(size_t(layer_.atlas_width * layer_.atlas_height));
    if (SDL_Surface* s = SDL_CreateSurface(layer_.atlas_width, layer_.atlas_height, SDL_PIXELFORMAT_RGBA32)) {
        if (SDL_Renderer* r = SDL_CreateSoftwareRenderer(s)) {
            SDL_SetRenderDrawColor(r, 255, 255, 255, 0);
            SDL_RenderClear(r);
            SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
            for (int c = 32; c < 127; ++c) {
                const char text[2] = {char(c), 0};
                SDL_RenderDebugText(r, float((c - 32) % kColumns * kCell + 1), float((c - 32) / kColumns * kCell + 1), text);
            }
            const SDL_FRect solid{float(15 * kCell), float(5 * kCell), kCell, kCell}; // the place of DEL is a solid cell
            SDL_RenderFillRect(r, &solid);
            SDL_RenderPresent(r);
            SDL_DestroyRenderer(r);
        }
        for (int y = 0; y < s->h; ++y) SDL_memcpy(pixels->data() + y * s->w, static_cast<uint8_t*>(s->pixels) + y * s->pitch, size_t(s->w) * 4);
        SDL_DestroySurface(s);
    }
    layer_.atlas = std::move(pixels);
    layer_.atlas_version = 1;
}
void Overlay::begin() { layer_.sprites.clear(); }
void Overlay::box(float x, float y, float w, float h, uint32_t rgba) {
    const float u = (15.5f * kCell) / float(layer_.atlas_width), v = (5.5f * kCell) / float(layer_.atlas_height);
    layer_.sprites.push_back({x, y, w, h, u, v, u, v, rgba});
}
void Overlay::text(float x, float y, float size, std::string_view s, uint32_t rgba) {
    for (const char ch : s) {
        const int c = uint8_t(ch) < 32 || uint8_t(ch) > 126 ? '?' : ch;
        if (c != ' ') {
            const float u = float((c - 32) % kColumns * kCell + 1), v = float((c - 32) / kColumns * kCell + 1);
            layer_.sprites.push_back({x, y, size, size, u / float(layer_.atlas_width), v / float(layer_.atlas_height), (u + kGlyph) / float(layer_.atlas_width), (v + kGlyph) / float(layer_.atlas_height), rgba});
        }
        x += size;
    }
}
} // namespace airxonix
