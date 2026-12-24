# Gameplay: player, lives, bonuses, score, timer, level end

Evidence levels: see `simulation-analysis.md`.

## Level record

28 signed bytes, table at 0x5B00B4; modes use it through `level_counts` (0x5B0074) and `first_level_indexes` (0x5B0094).

| Byte | Meaning |
|---|---|
| 0 | ball speed, cells per second |
| 1, 2 | number of soft and hard balls |
| 3, 4 | mine speed (cells per second) and number |
| 5, 6 | chaser and digger speed, 0 = not present |
| 7 | not read by the simulation |
| 8 – 12 | obstacle shape: 0 none, 1 rectangle, 2 circle |
| 13 – 17, 18 – 22 | obstacle centre x, z |
| 23 – 27 | obstacle half size or radius |

The time is the same for all levels.

## Player

The player moves from cell to cell: `player_from_cell`, `player_to_cell` and the part still to go (`player_cell_remainder`, 1 … 0).
The world position is derived from them. Diagonal movement does not exist, and a new direction takes effect only at the next cell.

| | On filled ground | Drawing a trail |
|---|---|---|
| Range | cells -4 … 67, also outside the field | inside the field |
| Stops | when no key is held; before a rising area | never, until the trail ends or he dies |
| Speed | rises with a held key, falls without | always `player_speed_limit` |
| Height | 0.008 | 0.014 |

Speed is in cells per ms. The limit is 0.03, 30 cells per second. At every cell on filled ground it changes by + 0.0015 x step for a
held key and - 0.0002 x step, and stays within 0.0001 and the limit. Because this happens per cell and not per step, the way from rest
to full speed depends on the step length: *measured* 216 ms for the first five cells with 8 ms steps, 160 ms with 16 ms, 270 ms
with 6 ms. While he rests, "per cell" means once per step.

`start_round` puts the player at cell (32, -2), but the level start sequence, which runs later, sets (32, -3): play begins there, three
cells in front of the field. After a lost life he stands on the border at (32, 0).

## Death

| Cause | Where it is set |
|---|---|
| Fire reaches the newest trail cell | 0x418BC5 |
| Next cell is the own trail | 0x417EF2 |
| Mine, chaser | 0x4182E4, 0x418426 |
| Time over | 0x417CF8 |

All set `player_died`; the next step takes the life. There is no protection: contacts are tested again from the first step after
the sequence. The mines start again above the field, the chaser flies away during the sequence.

Then, in this order (0x417B89, 0x41A240):

1. lives - 1; time left raised to 30 720 ms if it is less.
2. The trail burns up; its cells become open again. Captured ground stays.
3. The player falls, for contacts with a push away from the enemy, and explodes. About 4 000 ms of step time; the clock stands still.
4. With lives left he comes down on (32, 0). All mines go back to their start.
5. If the life bonus was more than 1 000 ms away it is drawn again. This also happens while it waits for its normal 1 000 000 ms.

Balls, digger, bonuses and rising areas go on during the sequence. The temporary effects of bonuses are not reset, except the
brightness, which the sequence sets itself. With no life left the game is over and the score goes to the high-score table without
any bonus. The level reports its end through the same return value (1 = done), so a game over with exactly 1 point would be taken for a
finished level (inferred).

## Lives

3 at the start of a game. More come from the life bonus and the surprise; the life bonus has no upper limit, the surprise gives one
only below 5 lives.

**Restart of a level** (Backspace, 0x4175F0): back to the lives and score at the start of the level. A game has 5 of these
(`restarts_left`). `play_level` takes one off (0x417DA0) whenever it is left with a state to resume, and that is also the case after loading:

- Loading from the choice of the game takes the number from the saved game.
- Loading during play (F3 or the Escape menu) takes it from the saved game and then costs one restart.
- A game saved with 0 restarts and loaded during play goes on with -1. Backspace only tests for "not 0", so restarts are unlimited
  from then on. This is original behaviour, seen in runs by the analysis of the program flow.

## Timer

`time_left_ms` starts at 60 x 1 024 = 61 440 and is reduced by the step length. The counter shows it divided by 1 024. Below 11 000 the
ticking sound runs. Below 0: time-over sign, death, as above. The time bonus adds 15 000; there is no upper limit.

## Score

| Event | Points |
|---|---|
| Newly filled cells | cells x `score_per_cell`, rounded to the nearest whole number per step; negative for lost cells |
| Every full 1 000 ms of play | - 50 |
| Score bonus | + 1 000 |
| Level done | time left x 50 / 1 000 (whole number) + trunc((percent - 100) x 1 000 x speed factor) |
| Last level of the mode | the same, + trunc(lives x 5 000 x speed factor), + trunc(5 000 x speed factor) |

The score never falls below 0 in play.

    difficulty = ball speed x (soft balls + 1.5 x hard balls) + 0.7 x mines x mine speed + 3 x (chaser speed + digger speed) + 10
    score_per_cell = 0.05 x speed factor² x difficulty

The speed factor is 0.8 … 1.05 (`timing-analysis.md`), so the slowest setting gives 64 percent of the points per cell.

*Measured:* percent 107, 30 000 ms, 4 lives, score 5 000, factor 1.05: 13 850 after a normal level, 40 100 after the last one.
Ball speed 10 with one soft ball: 1.0 per cell. Score 1 000 after 10 080 ms without a capture: 500.

The counter on the screen runs up by one point per ms of step time and jumps down at once (0x422100).

## Bonuses

Six records at 0x544640, one of each kind, always. `respawn_bonus` (0x415DF0) draws place and delay; `update_bonuses` (0x415FB0) runs them.

| # | Bonus | Delay until it appears, ms | Effect | Duration |
|---|---|---|---|---|
| 0 | Score | 16 000 + 0 … 7 x 1 200 | + 1 000 points | |
| 1 | Time | 12 000 + 0 … 7 x 1 100; if less time is left, half the time left | + 15 000 ms | |
| 2 | Life | 1 000 000, see below | + 1 life | |
| 3 | Slow | 10 000 + 0 … 7 x 800 | balls, mines, digger, chaser at 0.3 | back to 1 in 7 000 ms, + 0.0001 per ms |
| 4 | Accelerator | 10 000 + 0 … 7 x 1 000 | player limit 0.043 | back to 0.03 in 8 128 ms |
| 5 | Surprise | 9 000 + 0 … 7 x 1 200 | see below | |

The limits of the delays and all durations are *measured* with 8 ms steps.

**Place:** a random cell 0 … 63 in both directions, not closer than 5 cells to the cell of another bonus, also one that is still
waiting. It can lie on open, filled or border cells.

**Life of a bonus:** it appears at a height of 0.105, falls 0.0001 units per ms (about 1 s) and lies until something happens to it. It does
not expire. Ground height: 0.008 near filled cells, the height of a rising area, 0 on open floor. If the ground is destroyed it falls again.

- *Collected* by the player within 0.007 units, also in the last 0.004 units of its fall.
- *Destroyed* by mines, balls and the digger within 0.005 units. Balls and digger only reach bonuses on the open floor.
- Either way it is drawn again at once with a new delay.

A bonus inside a region that gets captured is kept and lifted. To collect one on open floor, the player has to cross it with a trail.

**Life bonus:** `life_bonus_progress` sums new filled cells, less lost ones, not below 0. Above 400 x lives it returns to 0 and the life
bonus comes within 1 000 ms. The count goes on over lives and levels. If the life bonus is destroyed, 400 x lives cells are
needed again.

**Surprise** (0x413D60) takes a random number 0 … 7:

| Number | Effect | Duration, ms |
|---|---|---|
| 0, 1, 4 | as score, time, accelerator | |
| 2 | the picture sways: roll up to 120/2 048 of a turn, fading | 12 000 |
| 3 | life with a chance of 10 in 32 and fewer than 5 lives, otherwise slow | |
| 5 | player limit 0.012 | 10 000 |
| 6 | camera moves back by 0.042 and returns slowly | 21 624 |
| 7 | darkness, fading | 5 560 |

*Measured* over 8 000 draws with 3 lives: 984, 996, 972, 999 (289 life, 710 slow), 986, 1 015, 992, 1 056. The bad ones (2, 5, 6, 7) also dim the
picture to 0.6 for a moment and have their own sound.

**Stacking:** effects of different kinds run side by side. The same effect again restarts it; it does not add up. Accelerator and the slow
player share one value, the later one wins.

**Cancelling:** a new level resets all of them, a lost life none except the darkness.

**Feedback** (names of the sound resources):

| Moment | Sound |
|---|---|
| falling, landing, destroyed | `bfly` as a loop, `bpop`, `fir1` with 128 particles |
| collected: score, time, life, slow | `bon0`, `bon1`, `bon2`, `bon3` |
| accelerator; surprises 2, 5, 6, 7 | `whip`; `sur1` |
| spoken, if speech is on, when the sign passes 0.03 | `bonu`, `time`, `life`, `slow`, `acce` |

Collecting kinds 0 to 4 also shows a sign that rises to 0.11. The models are `bonus_meshes` (0x57DA4C) and `bonus_label_meshes` (0x5799DC), in the
order of the kinds; label 5 is the time-over sign. How they are built belongs to the documents on drawing.

**Same step:** the player's contacts are tested before the bonuses. If he dies and reaches a bonus in the same step, he still gets it.
A capture comes before both; a bonus collected in the closing step counts, too.

## Level done

At the start of a step with percent ≥ 100 and no trail. 0x418E30 adds the points and plays about 4 000 ms; `play_level` returns 1 and
the next level starts with the same lives and score. For the last level of the mode (`level_number` = `levels_in_mode`) 0x4195D0
runs instead and the score is returned.

## Open

- The exact picture and length of the scripted sequences: see the documents on program flow.
- Whether the level table of every mode uses digger and chaser was not looked up here.
