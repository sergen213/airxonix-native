#pragma once
// The rules. Every function is one of the original's, under its name in docs/symbols.md, and does things in its order: random
// numbers, sounds and drawing are part of that order.
#include "game/world.h"

namespace airxonix::game {
struct Game;

// round.cpp
void start_game(Game&, float speed_factor, uint32_t level_count);
void start_round(Game&, const LevelRecord&);
void compute_step_length(Game&);
void update_percent_and_score(Game&);

// player.cpp
void read_play_input(Game&);
void request_level_restart(Game&);                      // Backspace: the level again, with the points and lives of its start
struct TrailDirection { int last = 0; };                // 1 forward, 2 backward, 3 left, 4 right while a trail is drawn
// The three parts of play_level that are rules. move_player: from cell to cell, touch_enemies, then position, camera and the
// sound of the engine.
void move_player(Game&, TrailDirection&, uint32_t step_ms);
void touch_enemies(Game&);                              // contact with mines and the chaser
void update_trail(Game&, uint32_t step_ms);             // fire along the trail; draws its posts
void remove_trail(Game&);                               // after a lost life: its cells are open again

// capture.cpp
void capture_enclosed_regions(Game&);
void update_rising_cells_and_effects(Game&, uint32_t step_ms);

// balls.cpp
void place_balls(Game&, int soft, int hard, float speed);
void update_balls(Game&, uint32_t step_ms);
void refresh_ball_rolling(Game&, Ball&);

// mines.cpp
void place_mines(Game&, int count, float speed);
void send_mines_to_start(Game&);
void update_mines(Game&, uint32_t step_ms);

// roamers.cpp: chaser and digger. The updates also draw.
void reset_chaser(Game&, int speed);
void place_digger(Game&, int speed);
void update_chaser(Game&, uint32_t step_ms);
void update_digger(Game&, uint32_t step_ms);

// bonuses.cpp
void respawn_bonus(Game&, int kind);
void update_bonuses(Game&, uint32_t step_ms);
inline constexpr int kSurpriseEffect = 6;               // for apply_bonus: decide by lot what a surprise does
void apply_bonus(Game&, int effect, Vector at);         // BonusKind up to Accelerator, kTimeOverLabel or kSurpriseEffect
void hide_bonus_labels(Game&);
void update_bonus_labels(Game&, uint32_t step_ms);      // draws

// effects.cpp: particles and the shock wave. The updates draw.
void burst_whole_trail(Game&), burst_burning_trail(Game&), burst_player_wreck(Game&);
void burst_explosion(Game&, Vector at);
void burst_broken_cell(Game&, int x, int z);
void burst_bonus(Game&, int kind);
void start_shock_wave(Game&, Vector at, Vector colour);
void update_burst_particles(Game&, uint32_t step_ms), update_wall_particles(Game&, uint32_t step_ms),
     update_bonus_particles(Game&, uint32_t step_ms), update_player_wreck_particles(Game&, uint32_t step_ms), update_shock_wave(Game&, float step_ms);

// actors_view.cpp: what every screen of a level draws in the same way
enum class Hidden : bool { Draw, Skip };                // bonuses that still wait above the picture, before they fall
void draw_bonuses(Game&, Hidden), draw_mines(Game&), draw_balls(Game&);
void draw_glints(Game&, bool with_mines), draw_ball_shadows(Game&);
void draw_standing_trail(Game&, uint32_t step_ms), draw_standing_roamers(Game&);    // pause and the menu in a level
} // namespace airxonix::game
