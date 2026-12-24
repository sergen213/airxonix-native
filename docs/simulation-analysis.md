# Simulation analysis

AirXonix 1.37, reference build Milka English. Addresses are those of that build; the same names are saved in zword and
used in `src/reference/field_state.h`.

Evidence levels used in this and the five documents below:

- **code**: read in the instructions (default when nothing is said);
- **measured**: the original function was run natively and gave this value. The measurements are now tests that call the program's own
  functions in every build (`tests/original/test_rules.cpp`);
- **inferred**: follows from the code, but was not run;
- **unverified**: open.

**Compared with the original under Wine:** 37 000 steps with a controlled clock and 4 000 with a real one are equal bit for bit, with captures,
fire, deaths by fire, own trail, mine or chaser and time, hard balls, digger, all six bonuses, the end of a level and of a group (`reference-baseline.md`).
That proves that the reference runtime runs the program as Wine does. The native game was then compared with the program in that runtime (`port-status.md`). It does not prove each sentence here; those rest on the levels above.
A real Windows computer was not used.

| Document | Subject |
|---|---|
| `territory-capture.md` | field, trail, fill, percent |
| `collision-analysis.md` | balls, mines, digger, chaser, contacts |
| `gameplay-analysis.md` | player, lives, bonuses, score, timer, level end |
| `timing-analysis.md` | step length, rounding, frame-rate effects |
| `input-analysis.md` | keys and direction rules |

## Structure

One turn of the loop in `play_level` (0x417B40) is one simulation step and one picture. There is no accumulator and no
interpolation. The scripted parts have loops of their own that call the same update functions:

| Loop | Address | Still updated in it |
|---|---|---|
| Level start | 0x41AFE0, after 0x41B5B0 or 0x41BC00 | 0x41AFE0: balls, bonuses, chaser, digger; 0x41B5B0: balls and bonuses; 0x41BC00 (devices without blending): nothing. Never mines and clock |
| Play | 0x417B40 | everything |
| Life lost | 0x41A240 | captured areas, balls, bonuses, digger, chaser (moving away); mines only until the player hits the ground |
| Level done | 0x418E30 | the same, all mines |
| Last level done | 0x4195D0 | the same |
| Pause | 0x41BE40 | rising bonus signs and the age of the trail posts |
| Leave dialogue | 0x41C510 | as in the pause |

## Order of one step

| # | What | Address |
|---|---|---|
| 1 | `player_died` set by the step before: life - 1, time raised to at least 30 720 ms, death sequence, life bonus drawn again. With 0 lives the level ends here | 0x417B89 |
| 2 | percent ≥ 100 and no trail: level done | 0x417C26 |
| 3 | step length | 0x417A10 |
| 4 | time left; below 0 the time-over sign appears and `player_died` is set | 0x417C4A |
| 5 | 50 points off for every full 1 000 ms | 0x417D17 |
| 6 | input | 0x417800 |
| 7 | save, load, pause; then the leave dialogue | 0x417D4B |
| 8 | player: as many cells as fit into the step; trail start, trail end, capture | 0x417DB3 |
| 9 | contact with mines, then with the chaser | 0x418274 |
| 10 | player and camera position | 0x41847F |
| 11 | captured areas rise, temporary effects run down | 0x4169A0 |
| 12 | balls | 0x4147A0 |
| 13 | mines | 0x414FE0 |
| 14 | bonuses; enemy speed recovers | 0x415FB0 |
| 15 | background, hover height, rotor, lamps | 0x41DF70, 0x418557 |
| 16 | **only if `RenderBegin` succeeds:** percent and score | 0x417A40 |
| 17 | drawing, bonus signs, particles | 0x41E400, 0x413F20 |
| 18 | trail hit, fire along the trail | 0x418AD8 – 0x418BE5 |
| 19 | chaser, then digger | 0x413B30, 0x4135D0 |

Consequences:

- Rows 16 to 19 belong to the simulation although they stand in the drawing part. Whoever runs the original must let `RenderBegin` succeed exactly
  once per step, or percent, fire, chaser and digger stand still while the rest goes on. In the native game they are ordinary parts of a step.
- The percentage used in row 2 is the one of the step before.
- A death flag is handled before the percentage. Time over or a mine in the step that reaches 100 percent costs the life first;
  with the last life the game is over in spite of 100 percent.
- A ball touches the trail in row 12, the fire starts in row 18 of the same step. A trail closed in row 8 is safe from the fire
  of earlier steps.

## State for interpolation, inspector and replay hash

"Hash" marks what decides the future of the game. "Show" marks what a renderer or an inspector needs.

| Global | Address | Size | Hash | Show |
|---|---|---|---|---|
| `field_grid` | 0x57EE3C | 4 096 bytes | x | x |
| `rising_heights` | 0x579948 | 16 floats | x | x |
| `initial_filled_cells`, `required_cells`, `filled_cell_count` | 0x577E54, 0x577E50, 0x577E58 | int each | x | x |
| `player_from_cell_x/z`, `player_to_cell_x/z` | 0x577E7C – 0x577E88 | 4 ints | x | x |
| `player_cell_remainder`, `player_speed` | 0x577E8C, 0x577E90 | floats | x | x |
| `player_x/y/z` | 0x577E98 – 0x577EA0 | 3 floats | x | x |
| `player_speed_limit` | 0x577F34 | float | x | x |
| `player_knockback_x/z` | 0x577F20, 0x577F24 | floats | x | |
| `trail_active`, `trail_length`, `trail_cells` | 0x577EC4, 0x544608, 0x578020 | int, int, 4 bytes per cell | x (without the age byte) | x |
| `trail_hit`, `trail_hit_cell_x/z`, `trail_fire_timer` | 0x577F14 – 0x577F1C, 0x579930 | ints | x | x |
| `player_died`, `player_died_by_contact` | 0x577F10, 0x579994 | ints | x | x |
| `ball_count`, `balls` | 0x547E18, 0x578828 | int, 0x50 per ball | x (cells, velocity, kind, world position) | x (also attitude) |
| `mine_count`, `mines` | 0x544728, 0x547D38 | int, 28 per mine | x | x |
| `mine_tumble_angle` | 0x577EE0 | float | | x |
| digger | 0x5446D8 – 0x5446FC | 10 values | x (without spin, bob, particle cursor) | x |
| chaser | 0x544700 – 0x544724 | 10 values | x (without spin and pulse) | x |
| `enemy_speed_factor` | 0x577E4C | float | x | x |
| `bonuses` | 0x544640 | 6 x 24 | x | x |
| `bonus_labels` | 0x577F58 | 6 x 16 | | x |
| `bonus_spin` | 0x577EEC | int | | x |
| `life_bonus_progress` | 0x577E74 | int | x | x |
| `time_left_ms`, `step_length_ms`, `speed_factor` | 0x577E64, 0x577ECC, 0x577E38 | int, int, float | x | x |
| `lives`, `score`, `percent`, `level_number`, `game_mode` | 0x577E60, 0x577E70, 0x577E6C, 0x577E68, 0x5B1DE0 | ints | x | x |
| `random_state` | 0x43F5E0 | int | x | |
| input flags | 0x577EF0 – 0x577F0C | ints | x | x |
| camera | 0x577EA8 – 0x577EC0 | 3 floats, 3 ints | | x |
| temporary picture effects | 0x535C20, 0x578820, 0x577F2C – 0x577F40 | | | x |
| particle arrays and counters | see the header | | wall particles only (*) | x |

(*) `burst_broken_cell` fills only free particles and draws three random numbers for each, so the number of free wall particles
changes the random sequence. The remaining life of the trail burst (`burst_time_left_ms`) matters in the same way: below 1 000 ms
the death sequence makes a new burst.

Three values of play are locals of `play_level` and in no global: the milliseconds since the last score loss, the last direction
while drawing a trail, and the part of the step still to be moved. A snapshot of the original between steps needs its stack for the first two; in the native game
they are members like all others, and a checkpoint copies them.

**Interpolation.** Balls, mines, chaser, digger and player move continuously. Do not blend across these jumps: a mine sent back to
cell (32, 65); a bonus drawn again (its height goes back up to 0.105); the player after a lost life; the chaser after a hit
(0.5, 0.25, 0.6); any change of `level_number`.

## What tells the state of the game

| Question | Answer |
|---|---|
| Trail being drawn | `trail_active` = 1 |
| Player hit | `player_died` = 1, only until the next step begins |
| Death sequence running | no global; function 0x41A240 is active. `chaser_direction_sign` = -1 there, but also after a finished level |
| Level done | `percent` ≥ 100 and `trail_active` = 0 at the start of a step; then 0x418E30 or 0x4195D0 is active |
| Time over | `time_left_ms` set to 0 together with `player_died`; label 5 is visible |
| Enemies slowed | `enemy_speed_factor` < 1; it is also the timer: (1 - factor) x 10 000 ms remain. Nothing in this game stops the enemies |
| Player faster or slower | `player_speed_limit` above or below 0.03; also its own timer |
| Darkness, pull-back, sway | `picture_brightness` < 1, `camera_pull_back_rate` ≠ 0, `camera_sway_amplitude` > 0 |
| Camera mode | there is none: one fixed view that follows the player at half his movement |

## Random numbers

0x42E83F is the Microsoft C runtime generator: state = state x 0x343FD + 0x269EC3, result bits 16 … 30, first state 1. At program
start `SeedRandom` (0x408E80) draws 13 to 76 numbers, depending on `GetTickCount`. With a simulated clock the sequence is fixed.
Everything shares this one sequence:

| Consumer | Numbers |
|---|---|
| `place_balls` | per ball: 2 for the direction, 2 per tried place, 2 for the look |
| `place_mines` | 1 per mine |
| `respawn_bonus` | 2 per tried place, 1 for the delay (none for the life bonus) |
| `place_digger`, new direction in `update_digger` | 4, 2 |
| `pick_next_music_track` | 1 |
| surprise bonus | 1, and 1 more for life or slow |
| Particles: digging | 48 |
| Particles: broken cell | 3 per particle, up to 48 |
| Particles: destroyed bonus | 384 |
| Particles: explosion | 1 536 |
| Particles: player wreck | 1 440 |
| Particles: burned trail | 3 per particle; the number per cell depends on the trail length **and on the quality option** |

A replay therefore needs the same quality option, step lengths and input. New decoration must not use this generator.

`GetTickCount` is read directly in `update_mines` and `burst_broken_cell`; it only limits how often a sound starts.

## Not examined

`start_round` and `init_play_globals` contain code of the registration check (globals with `registration` in their name). It was
recognised, named and left alone.
