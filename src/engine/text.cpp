#include "engine/text.h"
#include <algorithm>
#include "engine/canvas.h"

namespace airxonix::engine {
namespace {
constexpr size_t kCells = size_t(TextScreen::kColumns * TextScreen::kRows);

// Two triangles for each cell: 0 1 2, 0 2 3.
constexpr auto kIndices = [] {
    std::array<uint16_t, kCells * 6> indices{};
    for (size_t cell = 0; cell < kCells; ++cell)
        for (size_t i = 0; i < 6; ++i) indices[cell * 6 + i] = uint16_t(cell * 4 + std::array{0, 1, 2, 0, 2, 3}[i]);
    return indices;
}();

uint32_t darken(uint32_t colour, uint32_t brightness) {
    const auto channel = [=](int shift) { return (colour >> shift & 0xff) * brightness / 31 << shift; };
    return channel(16) + channel(8) + channel(0);
}
} // namespace

// 0x40b9f0, 0x40ba80 (large set); 0x40b6f0, 0x40b760. In texture pixels: a character is 8 x 16 and stands in a cell of 16 x 16.
void TextScreen::set_up(const CharacterSet& set, int screen_width, int screen_height) {
    constexpr float kPixel = 1 / 256.0f;
    const float width = (set.own_page ? 9.8f : 8.0f) * kPixel, height = 16 * kPixel;
    const float column_step = 16 * kPixel, row_step = (set.own_page ? 18.0f : 16.0f) * kPixel;
    const float first_u = (set.own_page ? 1.5f : 0.5f) * kPixel;
    float v = set.own_page ? kPixel : 1 - (float(set.rows) * 16 + 0.5f) * kPixel; // the lowest rows of the atlas
    auto glyph = glyphs_.begin();
    for (int row = 0; row < set.rows; ++row, v += row_step) {
        float u = first_u;
        for (int column = 0; column < set.columns; ++column, u += column_step) *glyph++ = {u, u + width, v, v + height};
    }
    all_codes_ = set.own_page;

    const float cell_width = float(screen_width) * 0.025f, cell_height = float(screen_height) * 0.06666667f;
    for (size_t i = 1; i < column_edges_.size(); ++i) column_edges_[i] = column_edges_[i - 1] + cell_width;
    for (size_t i = 1; i < row_edges_.size(); ++i) row_edges_[i] = row_edges_[i - 1] + cell_height;
    clear();
}

// 0x40bb30. The sets of the western editions leave out the codes 0x80 to 0x9f, which hold no letters.
void TextScreen::print(std::string_view text, uint32_t colour, int column, int row) {
    size_t cell = size_t(column + row * kColumns);
    for (const char character : text) {
        if (cell >= cells.size()) return;
        uint32_t glyph = uint8_t(character - 0x20);
        if (!all_codes_ && glyph >= 0x60) glyph = uint32_t(uint8_t(character)) - 0x60;
        cells[cell++] = glyph << 24 | (colour & 0xffffff);
    }
}

// 0x40bbc0
void TextScreen::set_colour(uint32_t colour, int column, int row) {
    uint32_t& cell = cells[size_t(column + row * kColumns)];
    cell = (cell & 0xff000000) + colour;
}

// 0x40bb80
void TextScreen::set_row_colour(uint32_t colour, int row) {
    for (int column = 0; column < kColumns; ++column) set_colour(colour, column, row);
}

// 0x40bb10, 0x40b8e0. Empty cells are drawn as well.
void TextScreen::draw(Canvas& canvas, uint32_t brightness) const {
    constexpr float kDepth = 0.99f, kInverseDepth = 1 / kDepth;
    std::array<axy::gfx::TlVertex, kCells * 4> vertices;
    auto vertex = vertices.begin();
    for (size_t i = 0; i < kCells; ++i) {
        const Glyph& glyph = glyphs_[cells[i] >> 24];
        const uint32_t colour = darken(cells[i], brightness);
        const size_t column = i % kColumns, row = i / kColumns;
        const float left = column_edges_[column], right = column_edges_[column + 1], top = row_edges_[row], bottom = row_edges_[row + 1];
        *vertex++ = {left, top, kDepth, kInverseDepth, colour, 0, glyph.left, glyph.top};
        *vertex++ = {right, top, kDepth, kInverseDepth, colour, 0, glyph.right, glyph.top};
        *vertex++ = {right, bottom, kDepth, kInverseDepth, colour, 0, glyph.right, glyph.bottom};
        *vertex++ = {left, bottom, kDepth, kInverseDepth, colour, 0, glyph.left, glyph.bottom};
    }
    canvas.draw_screen(vertices, kIndices);
}
} // namespace airxonix::engine
