#include "presentation/counters.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <span>
#include "app/settings.h"

namespace airxonix {
namespace {
std::atomic<CounterStyle> style_now{CounterStyle{}};

constexpr float kPanelDepth = 0.02f;               // the engine draws nothing else flat at this distance
constexpr float kMargin = 0.012f;                  // least gap between the left and the right counters, share of the width

struct Box { float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, u0 = 1e9f, v0 = 1e9f, u1 = -1e9f, v1 = -1e9f; };
Box box_of(std::span<const gfx::TlVertex> quad) {
    Box b;
    for (const auto& v : quad) {
        b.x0 = std::min(b.x0, v.x); b.x1 = std::max(b.x1, v.x); b.y0 = std::min(b.y0, v.y); b.y1 = std::max(b.y1, v.y);
        b.u0 = std::min(b.u0, v.u); b.u1 = std::max(b.u1, v.u); b.v0 = std::min(b.v0, v.v); b.v1 = std::max(b.v1, v.v);
    }
    return b;
}
bool is_panel(const gfx::Frame& f, const gfx::TlDraw& d) {
    if (d.world >= 0 || d.state.blend || d.state.texture >= f.textures.size() || d.vertex_count < 4 || d.vertex_count % 4) return false;
    const std::span<const gfx::TlVertex> all(f.tl_vertices.data() + d.first_vertex, d.vertex_count);
    if (std::ranges::any_of(all, [](const auto& v) { return std::fabs(v.z - kPanelDepth) > 1e-3f; })) return false;
    for (size_t at = 0; at < all.size(); at += 4) if (const Box b = box_of(all.subspan(at, 4)); b.x1 - b.x0 > float(f.width) / 2) return false;
    return true;
}

// Cuts glyphs and pictures out of the game's own page: light on black becomes light with transparency, on a soft dark shape that
// is a little larger. Only what a frame shows is prepared; the picture grows with it.
class CleanGlyphs {
public:
    static constexpr int kDetail = 3, kPad = 2, kWidth = 1024, kHeight = 512; // enlargement; texels around a glyph for its outline
    struct Glyph { int left, top, right, bottom; int x, y; };        // place on the page in texels, place in the picture
    // Null when the page cannot be read or everything is full.
    const Glyph* find(const gfx::Texture& page, const Box& b) {
        if (page.id != page_ || page.version != version_ || page.rgba.get() != pixels_.get()) {
            page_ = page.id; version_ = page.version; pixels_ = page.rgba;
            glyphs_.clear(); picture_.assign(size_t(kWidth * kHeight), 0); published_.reset();
            shelf_x_ = shelf_y_ = shelf_height_ = 0;
        }
        const Glyph wanted{int(std::floor(b.u0 * float(page.width) + 0.01f)), int(std::floor(b.v0 * float(page.height) + 0.01f)),
                           int(std::ceil(b.u1 * float(page.width) - 0.01f)), int(std::ceil(b.v1 * float(page.height) - 0.01f)), 0, 0};
        for (const Glyph& g : glyphs_) if (g.left == wanted.left && g.top == wanted.top && g.right == wanted.right && g.bottom == wanted.bottom) return &g;
        return add(page, wanted);
    }
    gfx::Texture texture() {
        if (!published_) { published_ = std::make_shared<const std::vector<uint32_t>>(picture_); ++edition_; }
        return {0xC0D16175u, edition_, kWidth, kHeight, published_, true};
    }
private:
    const Glyph* add(const gfx::Texture& page, Glyph g) {
        const int width = g.right - g.left, height = g.bottom - g.top;
        if (width <= 0 || height <= 0 || g.left < 0 || g.top < 0 || g.right > page.width || g.bottom > page.height) return nullptr;
        const int w = (width + 2 * kPad) * kDetail, h = (height + 2 * kPad) * kDetail;
        if (shelf_x_ + w > kWidth) { shelf_x_ = 0; shelf_y_ += shelf_height_; shelf_height_ = 0; }
        if (w > kWidth || shelf_y_ + h > kHeight || glyphs_.size() >= glyphs_.capacity()) return nullptr;
        g.x = shelf_x_; g.y = shelf_y_;
        shelf_x_ += w; shelf_height_ = std::max(shelf_height_, h);
        draw(page, g, w, h);
        published_.reset();
        glyphs_.push_back(g);
        return &glyphs_.back();
    }
    void draw(const gfx::Texture& page, const Glyph& g, int w, int h) {
        struct Pixel { float r = 0, g = 0, b = 0; };
        const auto texel = [&](int x, int y) -> Pixel {                // black around the glyph
            if (x < g.left || y < g.top || x >= g.right || y >= g.bottom) return {};
            const uint32_t c = (*page.rgba)[size_t(y * page.width + x)];
            return {float(c & 255) / 255, float(c >> 8 & 255) / 255, float(c >> 16 & 255) / 255};
        };
        const auto weights = [](float t) { const float a = -0.5f; return std::array{((a * (t + 1) - 5 * a) * (t + 1) + 8 * a) * (t + 1) - 4 * a, ((a + 2) * t - (a + 3)) * t * t + 1, ((a + 2) * (1 - t) - (a + 3)) * (1 - t) * (1 - t) + 1, ((a * (2 - t) - 5 * a) * (2 - t) + 8 * a) * (2 - t) - 4 * a}; };
        std::vector<Pixel> color(size_t(w * h));
        std::vector<float> cover(size_t(w * h));
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const float sx = (float(x) + 0.5f) / kDetail - 0.5f - kPad + float(g.left), sy = (float(y) + 0.5f) / kDetail - 0.5f - kPad + float(g.top);
            const int ix = int(std::floor(sx)), iy = int(std::floor(sy));
            const auto wx = weights(sx - float(ix)), wy = weights(sy - float(iy));
            Pixel sum;
            for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) {
                const Pixel p = texel(ix + i - 1, iy + j - 1);
                const float k = wx[size_t(i)] * wy[size_t(j)];
                sum.r += p.r * k; sum.g += p.g * k; sum.b += p.b * k;
            }
            const float light = std::max({sum.r, sum.g, sum.b}), t = std::clamp((light - 0.05f) / 0.33f, 0.f, 1.f);
            cover[size_t(y * w + x)] = t * t * (3 - 2 * t);
            color[size_t(y * w + x)] = sum;
        }
        // The outline: how much glyph is close by, blurred twice.
        std::vector<float> near(cover), next(cover.size());
        constexpr int kReach = kDetail;                               // one texel of the page
        for (int round = 0; round < 2; ++round) for (const bool along_x : {true, false}) {
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                float sum = 0;
                for (int i = -kReach; i <= kReach; ++i) {
                    const int px = along_x ? x + i : x, py = along_x ? y : y + i;
                    if (px >= 0 && py >= 0 && px < w && py < h) sum += near[size_t(py * w + px)];
                }
                next[size_t(y * w + x)] = sum / (2 * kReach + 1);
            }
            std::swap(near, next);
        }
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const size_t at = size_t(y * w + x);
            const float edge = std::min({x, y, w - 1 - x, h - 1 - y}) == 0 ? 0.f : 1.f; // neighbours in the picture never touch
            const float glyph = cover[at] * edge, dark = std::clamp(near[at] * 2.2f, 0.f, 1.f) * 0.72f * edge, alpha = glyph + dark * (1 - glyph);
            const float share = alpha > 0 ? glyph / alpha : 0, back = cover[at] > 0.02f ? std::min(1 / std::max(std::sqrt(cover[at]), 0.6f), 1.6f) : 1; // the darkened rim gets its own colour back
            const auto byte = [](float v) { return uint32_t(std::clamp(v, 0.f, 1.f) * 255 + 0.5f); };
            picture_[size_t((g.y + y) * kWidth + g.x + x)] = byte(color[at].r * back * share) | byte(color[at].g * back * share) << 8 | byte(color[at].b * back * share) << 16 | byte(alpha) << 24;
        }
    }
    uint32_t page_ = 0;
    uint64_t version_ = 0, edition_ = 0;
    std::shared_ptr<const std::vector<uint32_t>> pixels_, published_;
    std::vector<Glyph> glyphs_ = [] { std::vector<Glyph> v; v.reserve(64); return v; }(); // addresses stay valid
    std::vector<uint32_t> picture_;
    int shelf_x_ = 0, shelf_y_ = 0, shelf_height_ = 0;
};

// The largest scale at which the left and the right half of a row do not meet.
float fitting_scale(const gfx::Frame& f, float wanted) {
    float left[2] = {0, 0}, right[2] = {0, 0};     // reach from the edge, upper and lower row
    const float width = float(f.width), height = float(f.height);
    for (const gfx::TlDraw& d : f.tl_draws) if (is_panel(f, d)) for (uint32_t at = 0; at < d.vertex_count; at += 4) {
        const Box b = box_of({f.tl_vertices.data() + d.first_vertex + at, 4});
        const int row = b.y0 + b.y1 > height;
        if (b.x0 + b.x1 < width) left[row] = std::max(left[row], b.x1); else right[row] = std::max(right[row], width - b.x0);
    }
    for (int row = 0; row < 2; ++row) if (left[row] + right[row] > 0) wanted = std::min(wanted, std::max(1.f, width * (1 - kMargin) / (left[row] + right[row])));
    return wanted;
}
} // namespace

CounterStyle counter_style(const Settings& s) { return {float(std::clamp(s.counter_scale, 0.75, 2.0)), s.graphics.enhanced && s.clean_counters}; }
void set_counter_style(CounterStyle s) { style_now.store(s, std::memory_order_relaxed); }
CounterStyle current_counter_style() { return style_now.load(std::memory_order_relaxed); }

void restyle_counters(gfx::Frame& f, CounterStyle style) {
    if (style == CounterStyle{}) return;
    static CleanGlyphs glyphs;                     // game thread only
    const float scale = style.scale == 1 ? 1 : fitting_scale(f, style.scale), width = float(f.width), height = float(f.height);
    for (gfx::TlDraw& d : f.tl_draws) {
        if (!is_panel(f, d)) continue;
        const std::span<gfx::TlVertex> all(f.tl_vertices.data() + d.first_vertex, d.vertex_count);
        if (scale != 1) for (size_t at = 0; at < all.size(); at += 4) {
            const Box b = box_of(all.subspan(at, 4));
            const float x = b.x0 + b.x1 < width ? 0 : width, y = b.y0 + b.y1 < height ? 0 : height;
            for (auto& v : all.subspan(at, 4)) { v.x = x + (v.x - x) * scale; v.y = y + (v.y - y) * scale; }
        }
        if (!style.clean || f.textures.size() >= gfx::kNoTexture) continue;
        const gfx::Texture page = f.textures[d.state.texture];
        if (!page.rgba || page.width <= 0 || page.rgba->size() < size_t(page.width) * size_t(page.height)) continue;
        std::array<const CleanGlyphs::Glyph*, 64> found{};
        bool complete = all.size() / 4 <= found.size();
        for (size_t at = 0; complete && at < all.size(); at += 4) complete = (found[at / 4] = glyphs.find(page, box_of(all.subspan(at, 4)))) != nullptr;
        if (!complete) continue;                   // better the original's plates than half of them
        for (size_t at = 0; at < all.size(); at += 4) {
            const Box b = box_of(all.subspan(at, 4));
            const CleanGlyphs::Glyph& g = *found[at / 4];
            // Texels of the page per unit of the quad; the outline reaches beyond it.
            const float to_x = (b.u1 - b.u0) * float(page.width) / (b.x1 - b.x0), to_y = (b.v1 - b.v0) * float(page.height) / (b.y1 - b.y0);
            const float out_x = 1.8f / to_x, out_y = 1.8f / to_y;
            for (auto& v : all.subspan(at, 4)) {
                v.x += v.x * 2 < b.x0 + b.x1 ? -out_x : out_x; v.y += v.y * 2 < b.y0 + b.y1 ? -out_y : out_y;
                const float px = b.u0 * float(page.width) + (v.x - b.x0) * to_x, py = b.v0 * float(page.height) + (v.y - b.y0) * to_y;
                v.u = (float(g.x) + (px - float(g.left) + CleanGlyphs::kPad) * CleanGlyphs::kDetail) / CleanGlyphs::kWidth;
                v.v = (float(g.y) + (py - float(g.top) + CleanGlyphs::kPad) * CleanGlyphs::kDetail) / CleanGlyphs::kHeight;
            }
        }
        d.state.texture = uint8_t(f.textures.size());
        d.state.blend = true; d.state.src_blend = 5; d.state.dst_blend = 6; // SRCALPHA, INVSRCALPHA
        d.state.linear = true;
        f.textures.push_back(glyphs.texture());
    }
}
} // namespace airxonix
