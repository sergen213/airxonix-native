#pragma once
// Text and boxes drawn by the application itself: notices, replay controls, the developer overlay.
#include <string_view>
#include "renderer/renderer.h"

namespace airxonix {
class Overlay {
public:
    Overlay();                                            // renders the glyph atlas once
    void begin();
    void box(float x, float y, float w, float h, uint32_t rgba);
    void text(float x, float y, float size, std::string_view, uint32_t rgba = 0xffffffff); // size = glyph height in pixels, ASCII
    static float width(std::string_view s, float size) { return float(s.size()) * size; }
    const axy::render::UiLayer* layer() const { return layer_.sprites.empty() ? nullptr : &layer_; }
private:
    axy::render::UiLayer layer_;
};
} // namespace airxonix
