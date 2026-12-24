#pragma once
// The field as it is drawn. What the screens call is declared in models.h; here is what the start of the program and the
// tests need as well.
#include <array>
#include "game/records.h"

namespace airxonix::game {
struct Game;

// Places and shades of the field that never change.
struct FieldTables {
    // The edges between the cells: world position and texture coordinate, the same along x and z. Edge 64 is the outer edge
    // of the last cell. One more, because the shadows of the walls lean over by a cell.
    static constexpr int kEdges = kFieldCells + 2;
    std::array<float, kEdges> edge{}, texture{};
    float floor_shade = 0;      // of the open floor; everything else has a fixed shade
};
const FieldTables& field_tables();

// Where the numbers of the panel stand, in pixels of the original's screen.
struct CounterPlaces {
    struct Place { float x, y; } lives, time, score, level, percent;
};
CounterPlaces counter_places(uint32_t screen_width, uint32_t screen_height);
void build_counter_panel(Game&);    // digits and little pictures, once at the start
void draw_counter_panel(Game&, uint32_t step_ms); // counts the shown numbers on and draws them
} // namespace airxonix::game
