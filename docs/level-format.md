# Level data

Source: resource `SOUNDINF`, type `BIN`, 7 332 bytes, in every `program.exe`. The name is misleading; it holds the level table.
Reference build: Milka English. Structures: `LevelTable` in `src/game/profile_records.h`, `LevelRecord` in `src/game/records.h`.

**Evidence.** Code: the only writer is `load_level_table` (0x420F60), the only reader of a record is `start_round` (0x417190).
Data: a parser went over the resource of all six builds; every byte belongs to a field below.
Run: all 82 levels were started in the original program and the counts and speeds in memory equalled their records.
No level contents are reproduced here.

## Layout

| Offset | Address after loading | Type | Content |
|---|---|---|---|
| 0x0000 | 0x5B0010 | u32 | number of groups: 5 |
| 0x0004 | 0x5B0014 | char[8][12] | names: 11 characters padded with spaces, then 0; three unused, all zero |
| 0x0064 | 0x5B0074 | u32[8] | levels in the group |
| 0x0084 | 0x5B0094 | u32[8] | index of the group's first record |
| 0x00A4 | 0x5B00B4 | LevelRecord[256] | records of 28 bytes |

| Group | Name in the English builds | Levels | Records |
|---|---|---|---|
| 0 | EASY | 7 | 0 – 6 |
| 1 | CLASSIC | 15 | 7 – 21 |
| 2 | MODERN | 20 | 22 – 41 |
| 3 | HARD | 20 | 42 – 61 |
| 4 | EXTREME | 20 | 62 – 81 |

Records 82 to 255 are filler: evenly spread values from 0 to 127 without meaning. They are not hidden levels.

**Editions.** Counts, first indexes and all 256 records are identical in the six builds. The names are the same in Milka English and
Greenstreet; Bosnian, Croatian, Serbian and Slovenian have their own.

## Level record

All fields are signed bytes. "Range" is what the 82 levels use.

| Offset | Field | Range | Meaning |
|---|---|---|---|
| 0 | `ball_speed` | 8 – 18 | cells per second at speed factor 1, both kinds of balls |
| 1 | `soft_ball_count` | 0 – 8 | |
| 2 | `hard_ball_count` | 0 – 7 | these break filled cells |
| 3 | `mine_speed` | 8 – 18 | cells per second |
| 4 | `mine_count` | 1 – 6 | mines run on filled ground |
| 5 | `chaser_speed` | 0, 6 – 14 | flying enemy that follows the player; 0 = none; × 0.002 units per second |
| 6 | `digger_speed` | 0, 8 – 15 | enemy that clears filled cells; 0 = none; same unit |
| 7 | `unused` | 0 – 127 | filler, never read |
| 8 | `obstacle_shape[5]` | 0 – 2 | 0 none, 1 rectangle, 2 circle |
| 13 | `obstacle_centre_x[5]` | 0 – 64 | cells, from the left |
| 18 | `obstacle_centre_z[5]` | 0 – 64 | cells, from the front |
| 23 | `obstacle_half_size[5]` | 0 – 13 | cells |

Obstacles are ground that is filled at the start:

- Rectangle: cells from centre − size to centre + size − 1 in both directions, so always a square.
- Circle: cells with squared distance to the centre below size². It may reach over the edge; only cells 1 to 62 are written.

A digger or chaser speed counts as "present" when it is not 0. The first and last row and column are always filled (252 cells).

What is **not** in the record and the same in every level: 60 "seconds" of 1 024 ms, the start of the player at (32, −2), three lives per
game, the bonuses, the music (least used track) and the pictures (least used of 12 texture sets). They are chosen at random, not by level.

**Goal.** 100 percent are 4 096 − cells filled at the start − 100 × soft balls − 120 × hard balls − 100 if there is a digger. In the
82 levels that is between 2 558 and 3 644 cells.

**Difficulty** (enters the points per captured cell, see `gameplay-analysis.md`):
ball speed × (soft + 1.5 × hard) + 0.7 × mine speed × mine count + 3 × (chaser speed + digger speed) + 10.

## Using a level of one's own

In the original; how the native game does it is in `level-editor.md`. The table is ordinary writable memory, loaded once at the start and only read afterwards. `start_round` reads the record at
`level_table + 28 × (first_level_indexes[group] + level − 1)` before each start of a level, also after Backspace, loading and Ctrl+R.

1. After the start of the program (first picture of the main menu or later) write 28 bytes over an entry.
2. Start that level. A level that is running does not change; Backspace restarts it with the new record.
3. Write the original 28 bytes back afterwards. The program file itself is never touched.

Run: a record was written over the first level of Easy while the choice of the group was on the screen. The level started with the ball,
the digger, the obstacle and the goal of 3 224 cells that the record asks for.

A longer list also works on paper: `level_counts` and `first_level_indexes` are read at every use, and records 82 to 255 are free. Not
tried. Keep the group's level count at 99 or less, the panel shows two digits.

### Limits

The program checks **nothing**. A level editor must:

| Rule | Otherwise |
|---|---|
| soft + hard ≤ 16 | the array of balls overflows into other variables |
| mines ≤ 8 | the ninth mine overwrites the number of balls |
| all fields 0 … 127 | they are signed; counts below 0 become huge |
| rectangles inside the field: 0 ≤ centre − size and centre + size ≤ 64 | below 0 it is left out, above 64 it writes into the next row or behind the field |
| goal above 0 | division by zero, or a level that cannot end |
| room for every ball: a cell from 4 to 59 in x and z, no filled cell of rows and columns 1 to 62 nearer than 4 cells, other balls at least 5 cells away | the search for a place never ends and the program hangs |
| at least one ball | not tried; the enclosed area is defined by the balls and the digger |

The consequences in this table were read in the code, not tried. The search for places is random. The tightest original level has 2 063 cells where a first ball fits, so stay far from the minimum.
The capacities 16 and 8 follow from the distance to the next variable; no original level has more than 8 balls or 6 mines.

Recommended for an editor: ball and mine speeds up to 18, chaser up to 14, digger up to 15 as in the original. Higher values are read,
but were not tried.
