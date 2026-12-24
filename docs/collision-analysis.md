# Balls, mines, digger, chaser and their contacts

Evidence levels: see `simulation-analysis.md`. All speeds stay constant during a level; nothing accelerates with time. Only the
level record and the slow bonus change them.

## Overview

| Enemy | Moves on | Kills by | Speed from the level record | Removed by |
|---|---|---|---|---|
| Soft ball | open cells | burning the trail | byte 0, cells per second | nothing |
| Hard ball | open cells, breaks filled ones | burning the trail | byte 0 | nothing |
| Mine | filled cells and the ground around the field | touching the player | byte 3, cells per second | losing the ground under it: starts again |
| Digger | everywhere, opens 4 x 4 cells | burning the trail | byte 6, x 0.64 cells per second | nothing |
| Chaser | in the air | touching the player | byte 5, x 0.64 cells per second | nothing |

A ball or the digger never touches the player itself; there is no such test in the program. The names digger and chaser are ours.
The help text of the game shows device, soft ball, hard ball and mine, not these two.
They appear only in the groups Modern, Hard and Extreme: the chaser in 26 levels, the digger in 26, both in 8 (level table of the program).

All speeds are multiplied by `enemy_speed_factor` (1, after the slow bonus 0.3), except the first move of the digger after a turn.

## Balls

Record of 0x50 bytes at 0x578828; `Ball` in `field_state.h`. Positions and velocities are floats in cells. Radius and mass do not
exist as numbers: the size of a ball is "its cell and the eight around it".

**Start** (`place_balls`, 0x414230): soft balls first, then hard ones. Whole cell 4 … 59, at least 4 cells from everything filled and
at least 5 from every ball placed before. Direction 22.5° + 0 … 31 x 1.41° in a random quadrant, so a ball never starts along an axis.
There is no limit of attempts: a level without room would hang the game (inferred, matters for a level editor).

**Movement** (`update_balls`, 0x4147A0): sub-steps of 2 ms, as many as needed to cover the step. An odd step is therefore rounded
**up**: 7 ms move the ball for 8 ms. The velocity in the record is the distance per sub-step.

**Bounce**, tested in every sub-step whose target lies in another cell than the start; positions are rounded to 1/65 536 cell
for this test:

1. Look at the eight neighbours of the new cell, not at the cell itself. All open: no contact.
2. Only x or only z changed: turn that component.
3. Both changed: test the cell (old x, new z) in the same way. Free: turn x. Otherwise test (new x, old z). Free: turn z.
   Otherwise turn both.
4. Any trail cell among the tested neighbours sets `trail_hit`.
5. Open cells: hard ball around the new cell, soft ball around the old one (`territory-capture.md`).
6. Move with the new velocity in the same sub-step.

Speed is preserved exactly; there is no friction, no spin effect and no randomness. A ball that stays inside one cell for several
sub-steps tests nothing there. A bounce in a corner costs one sub-step like any other. In a passage less than three cells wide a ball
turns in every new cell.

At most one cell can be crossed in a sub-step for level speeds up to 127 (0.254 cells), so nothing is tunnelled.

*Measured:* level byte 10 gives 0.0100 cells per ms with steps of 6, 8, 10 and 16 ms, 0.0120 with 5, 0.0114 with 7, 0.0111 with 9.
A ball moving in +x towards a wall that starts at column 60 turned at x = 58.98.

**Ball against ball**: once per step, before ball i moves, against every later ball. Closer than 3 cells: for each axis the two
velocity components are exchanged if the balls approach on that axis. This is the elastic exchange of equal masses, done per axis
and not along the line of centres. *Measured* with (0.02, 0.01) against (-0.01, 0.03) at a distance of 2.9 in x: (-0.01, 0.03)
and (0.02, 0.01).

**Ball against digger**, once per step before the balls move: closer than 0.01 units (3.2 cells), both velocity components of the
ball are pointed away from the digger, and the digger chooses a new direction.

**Rolling** is only for the picture: `heading`, `roll_angle` and `roll_rate` = speed x 125 per ms in units of 2 048. At each bounce
the roll so far is folded into the attitude matrix.

## Mines

Record of 28 bytes at 0x547D38, functions 0x414E60, 0x414F20, 0x414F70, 0x414FE0.

- All mines start at cell (32, 65), beyond the far edge, and hang above it: 0.5 + 0.2 x index at the level start, 0.1 + 0.2 x index
  after a lost life. They sink 0.0001 units per ms, so they land 5 s + 2 s x index after the start of play (*measured* for the first)
  or 1 s + 2 s x index after a lost life. During the level start sequence they do not sink.
- Before landing a mine neither moves nor meets other mines.
- Direction: 45° away from the viewer, ± 0.3 radians, in turn to the left and to the right.
- Movement and turning follow the rules of the balls, with one difference: only the new cell itself is tested. Blocked is every
  cell outside -4 … 67 and every inner cell (1 … 62) that is not 0x20. *Measured* range in x: -4.0 … 68.0.
- Two landed mines closer than √6 = 2.45 cells exchange velocity components like the balls.
- If the mine's cell is no longer filled at the end of a step, it explodes and starts again as after a lost life. The cell tested
  is the one before the last sub-step.

**Contact with the player**, before the mines move: distance below 0.0065 units (2.08 cells) and the mine lower than 0.015. The player
dies, the mine explodes and hangs at 1.7, which keeps it away for 17 s. The player is thrown away from it with 0.00007 units per ms.
The death sequence resets all mines afterwards.

Mines also destroy bonuses (`gameplay-analysis.md`).

## Digger

Globals 0x5446D8 – 0x5446FC, functions 0x4134C0 and 0x4135D0. Present if byte 6 of the level record is not 0.

- Runs along one axis for 0.04 + 0 … 31 x 0.0008 units (13 to 21 cells), then takes a random direction out of four; the old one may
  come again. It also turns when it would leave 0.41 … 0.59 or a ball has touched it.
- Every step it opens 4 x 4 cells. A trail cell among them sets the trail on fire at the digger's cell.
- It keeps its region open in a capture, like a ball.
- It moves during the drawing part of a step.

## Chaser

Globals 0x544700 – 0x544724, functions 0x413AE0 and 0x413B30. Present if byte 5 is not 0.

- Starts at (0.5, 0.25, 0.5), sinks 0.00004 units per ms to 0.022 and stays there.
- Aims at the player for 4 096 ms, then keeps its course for 4 096 ms (`chaser_clock & 0x13FF` below 0xC00). *Measured:* it aims
  in 512 of 1 024 steps of 8 ms. The clock is never reset, so the phase carries over to the next life and level.
- The field does not stop it; it can leave the picture.
- Contact below 0.01 units (3.2 cells) and lower than 0.025: the player dies, the chaser goes to (0.5, 0.25, 0.6).
- While the player is dying or the level is ending it flies away from him.

## Contact distances

| Pair | Distance | Address of the test |
|---|---|---|
| Ball – ball | 3 cells | 0x414942 |
| Ball – wall or trail | neighbour cell | 0x414BFD |
| Ball – digger | 0.01 units | 0x41482E |
| Mine – mine | √6 cells | limit loaded at 0x414FF0 |
| Mine – player | 0.0065 units, height below 0.015 | 0x418298 |
| Chaser – player | 0.01 units, height below 0.025 | 0x418397 |
| Bonus – player | 0.007 units, bonus below 0.012, player below 0.03 | 0x416191 |
| Bonus – mine | 0.005 units, bonus below 0.01 | 0x416236 |
| Bonus – ball, digger | 0.005 units, bonus below 0.004 | 0x4162AB, 0x41630D |

All of them compare squared distances with "less than".

## Precision

`play_level` runs with the x87 unit at 24-bit precision (`SetFpuSinglePrecision`, called before every round). Sums and products are
rounded to single precision, conversions to whole numbers cut the fraction except where noted. A reimplementation has to do the
same; the runtime of this project avoids the question by running the original code.
