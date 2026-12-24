# Territory capture

Evidence levels: see `simulation-analysis.md`.

## Field

`field_grid` (0x57EE3C) holds one byte per cell, 64 x 64, index z x 64 + x. Two more rows (64, 65) are filled once at program start
(0x41CFB0). One cell is 1/320 = 0.003125 world units; cell (0, 0) starts at world (0.4, 0.4), the field ends at 0.6. +x is right,
+z is away from the viewer, y is up.

| Value | Meaning | Counts as filled | Player | Balls | Mines |
|---|---|---|---|---|---|
| 0 | open | no | starts or continues a trail | move here | bounce |
| 1 … 15 | captured, still rising | yes | blocked while no trail is drawn | bounce | bounce |
| 0x20 | filled | yes | moves freely, ends a trail | bounce | move here |
| 0x40 | trail | no | dies | bounce, set it on fire | bounce |

Collision works on whole cells only. The surface height is 0.008 for filled cells, 0 for open ones.

`start_round` (0x417190) clears the grid, fills the outermost row and column on all four sides (252 cells) and then up to five
obstacles from the level record:

- rectangle: centre - size … centre + size - 1 in both directions;
- circle: cells whose squared distance to the centre is below size²; rows and columns 1 … 62 only.

Later nothing distinguishes these cells from captured ones.

## Trail

While the player crosses open cells, each cell he leaves is appended to `trail_cells` (0x578020) and marked 0x40 in the grid. An
entry holds x, an age for the picture, z and a burning flag.

- The trail starts when the player's **next** cell is open. `trail_active` becomes 1 as he leaves the filled ground, before he is
  over the open cell. The first entry is written one cell later.
- It ends when his next cell is 0x20, again on leaving the last open cell.
- A next cell that is 0x40 is death by the own trail. A press in the opposite direction cannot cause it, see `input-analysis.md`.
- A next cell that is still rising (1 … 15) neither stops the player nor ends the trail; the trail runs on over it (code).

### Fire

A ball that bounces with a trail cell among its neighbours, or the digger digging one, sets `trail_hit` with a cell. In the drawing
part of the same step (0x418AD8) all entries less than two cells from it in x and z start burning. Then, every 17 ms of step time
(`trail_fire_timer`), the fire moves one entry towards both ends. When it reaches the newest entry, `player_died` is set.

The fire makes 58.8 cells per second, the player 30. *Measured:* fire at the 6th of 20 cells reached the player after 424 ms, when the
trail was 32 cells long.

A trail of one cell never burns through, because the last entry is only looked at while the fire moves (inferred).

### Length limit

The array has room for 512 entries and the length is not checked. *Measured:* entry 513 overwrites `brightness_recovery`
(0x578820), entry 515 the position of the first ball (0x578828), which jumps. A trail of 512 cells takes 17 s; the open field of
an empty level has 3 844 cells, so a player can do it. This is original behaviour.

## Closing the trail (0x417F12)

1. Every trail entry is written back: not burning = 0x20, **burning = 0 (open)**. The cell the player leaves becomes 0x20.
2. Particles for the burning entries.
3. `capture_enclosed_regions` (0x416860).
4. `trail_active` and `trail_length` become 0, so the fire is over and the player lives.

A trail that burned in part leaves gaps, and the area behind it may stay open.

`capture_enclosed_regions` decides as follows:

1. Take the first free number 1 … 15 (a number is free when its height in `rising_heights` is 0) and give it the height 0.0001.
2. Write it into **every** open cell of the field.
3. For each ball, in the order of the array: open the region connected with its cell again (`release_connected_region`, 0x4167F0).
4. The same for the cell of the digger, if the level has one.
5. If any cell still has the number: capture sound.

So a region is captured exactly when it contains no ball and no digger. Its size does not matter; the smaller side is not
preferred. Regions left over from an earlier closing are tested again, so an area whose ball has moved out is taken by the next
trail, wherever that one is. Mines, chaser, bonuses and the player do not count.

Regions are connected over the four sides, not over corners. The recursion visits z + 1, z - 1, x + 1, then x - 1; the order has no
influence on the result. The cell of a ball is the whole part of its position.

*Measured:* cut along column 32 with one ball on each side: nothing captured. Both balls left: 1 860 cells captured. Ball left and
digger right: nothing captured. Rectangle of 19 x 30 cells enclosed by 50 trail cells: 620 cells, 16 percent.

If all 15 numbers were in use, the program would write number 16 and overwrite `burst_particle_count` (0x579988). Each number is
in use for 0.4 s only, so this needs 16 captures in that time (inferred, not expected).

## Rising and what it destroys

`update_rising_cells_and_effects` (0x4169A0) raises each number by 0.00002 units per ms. Above 0.008 its cells become 0x20. *Measured:*
400 ms with steps of 8 ms.

The fill destroys and moves nothing by itself:

- A ball is never inside a captured region, by the rule above.
- A bonus lying there is lifted to the height of the area. It stays collectable.
- Mines enter the area once its cells are 0x20.

## Losing territory

| Cause | Cells opened |
|---|---|
| Hard ball bounces | the eight neighbours of the cell it would have entered, centre clamped to 2 … 61 (0x414630); that cell itself is not changed |
| Soft ball bounces | the eight neighbours of the cell it is in. These are normally open already, so nothing happens; only a cell filled since it entered can be lost |
| Digger | 4 x 4 cells: from one before its cell to two after it, in both directions, in every step |

The outer border survives in all cases. The open cells appear at once; there is no falling animation in the grid. Rising and trail
cells are removed in the same way. A trail cell opened by a hard ball no longer kills the player who crosses it, but its entry
stays in `trail_cells` and is filled when the trail closes, unless it burns.

*Measured:* a hard ball that meets a straight wall removes 3 cells, a soft one none.

A mine whose cell is opened explodes and starts again, see `collision-analysis.md`.

## Percent

`update_percent_and_score` (0x417A40), once per step:

    filled   = number of cells of all 4 096 with (value & 0x3F) ≠ 0
    percent  = 100 x max(filled - initial, 0) / required, whole number, rounded down
    required = 4 096 - initial - 100 x soft balls - 120 x hard balls - (100 if the level has a digger)

`initial` is counted after the obstacles are placed. The level is done at 100 percent; the value can exceed 100, and the excess is
worth points. An empty level with one soft ball needs 3 744 cells (*measured*).

Because trail cells do not count, percent changes only at the closing, and at once for the whole area, before it has risen.
Destroyed cells lower percent and score.

## Consequences for the enhanced picture

- Build the geometry from `field_grid` and `rising_heights`. Do not run a fill of our own.
- The change from trail to area happens in one step; the last trail entries of the step before are needed for an effect.
