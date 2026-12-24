#pragma once
// Levels made by players. A custom level takes the place of the first level of the group that is chosen; menus and later
// levels stay the original's. What a level record cannot hold is put into the round while it is set up.
#include "game/levels.h"

namespace airxonix::game {
struct Game;
struct World;
// Of the round being played; nullptr in an original level.
const CustomLevel* custom_level_of(const Game&);

void fill_custom_cells(World&, const CustomLevel&);     // ground besides border and obstacles
void place_custom_balls(Game&, const CustomLevel&);     // moves balls that were placed at random to the places the level names
void adjust_custom_round(World&, const CustomLevel&);   // time and goal, at the end of the set-up
void hold_custom_start(World&, const CustomLevel&, uint32_t step_ms, bool landing); // before every step until play begins
bool balls_wait(const CustomLevel&);                    // they stand still until play begins
} // namespace airxonix::game
