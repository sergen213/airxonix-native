#pragma once
// The text screen: 15 rows of 40 characters, each cell (character - 0x20) << 24 | 0xRRGGBB.
#include <array>
#include <cstdint>
#include <string_view>

namespace airxonix::reference { struct EngineAccess; }
namespace airxonix::engine {
class Canvas;
struct CharacterSet {                   // where the pictures of the characters are
    int columns = 16, rows = 6;         // 6 rows: menus, 10: text pages (both at the bottom of the atlas), 14: translated editions
    bool own_page = false;              // the translated Milka editions
};
class TextScreen {
public:
    static constexpr int kColumns = 40, kRows = 15;
    std::array<uint32_t, kColumns * kRows> cells{};
    void set_up(const CharacterSet&, int screen_width, int screen_height); // InitTextSystem, InitWideTextSystem; clears the text
    void clear(uint32_t cell = 0) { cells.fill(cell); }                    // TextCls
    void print(std::string_view, uint32_t colour, int column, int row);    // TextPrint
    void set_colour(uint32_t colour, int column, int row);                 // TextSetColor
    void set_row_colour(uint32_t colour, int row);                         // TextSetStrColor
    void draw(Canvas&, uint32_t brightness) const;                         // TextShow: 0 ... 31
private:
    friend struct airxonix::reference::EngineAccess;
    struct Glyph { float left, right, top, bottom; };   // in the texture
    std::array<Glyph, 256> glyphs_{};                   // a smaller set leaves the rest of a larger one in place
    std::array<float, kColumns + 1> column_edges_{};    // of the cells, in pixels
    std::array<float, kRows + 1> row_edges_{};
    bool all_codes_ = false;                            // the set has a picture for every code from 0x20
};
} // namespace airxonix::engine
