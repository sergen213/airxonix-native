# Timing

Evidence levels: see `simulation-analysis.md`.

## Step length

1. `FrameClock` (0x405BF0, from `RenderEnd`) reads `GetTickCount` and waits in a loop until at least **6 ms** have passed since the
   last picture. It keeps the last four lengths.
2. `GetMiddleDTM` (0x405BB0): their sum divided by 4, rounded down, at most **100**.
3. `compute_step_length` (0x417A10): times `speed_factor`, rounded down, stored in `step_length_ms`.

`speed_factor` = 1 + (speed option - 800) x 0.00025. The option runs from 0 to 1 000 and is 800 by default: 0.8 … 1.05.

*Measured* steps for a mean frame time:

| Speed factor | 6 | 8 | 10 | 16 | 20 | 33 |
|---|---|---|---|---|---|---|
| 0.80 | 4 | 6 | 8 | 12 | 16 | 26 |
| 0.90 | 5 | 7 | 9 | 14 | 18 | 29 |
| 1.00 | 6 | 8 | 10 | 16 | 20 | 33 |
| 1.05 | 6 | 8 | 10 | 16 | 21 | 34 |

The fraction is lost twice. A setting above the default has no effect at all below 20 ms per picture.

## How fast the original runs

Calculated from the rules above with an exact clock of 1 ms, in percent of real time. First number: clock, player, mines' sinking, bonuses.
Second number: balls and mines, whose sub-steps round an odd step up.

| Pictures per second | Factor 0.8 | Factor 1.0 | Factor 1.05 |
|---|---|---|---|
| 30 | 78 / 78 | 99 / 102 | 102 / 102 |
| 60 | 72 / 72 | 96 / 96 | 96 / 96 |
| 75 | 75 / 75 | 97.5 / 105 | 97.5 / 105 |
| 90 | 72 / 72 | 99 / 108 | 99 / 108 |
| 100 | 80 / 80 | 100 / 100 | 100 / 100 |
| 120 | 72 / 72 | 96 / 96 | 96 / 96 |
| 125 | 75 / 75 | 100 / 100 | 100 / 100 |
| 144 | 69 / 80 | 98 / 109 | 98 / 109 |
| 165 | 66 / 66 | 99 / 99 | 99 / 99 |

Above about 166 per second the 6 ms wait limits the original. On Windows `GetTickCount` itself advances in coarser jumps; how that
changed the feel in 2001 is unverified.

## What depends on the step length

| Effect | Cause | Size |
|---|---|---|
| Balls and mines against everything else | sub-steps of 2 ms, rounded up | none for even steps, + 20 % at 5 ms, + 14 % at 7 ms |
| Start of the player from rest | acceleration is applied per cell with the whole step | five cells: 270 ms at 6 ms, 216 at 8, 190 at 10, 160 at 16, 140 at 20 (*measured*) |
| Ball against ball, digger, player contacts | tested once per step | up to one step late |
| Fire along the trail | 17 ms units, but tested once per step | up to one step late |
| Digger | opens cells once per step | none below one cell per step |
| Random sequence | events fall into other steps | another game |
| Steps above 100 ms | cut | the game slows down |

The player's movement itself is exact: the loop splits a step at every cell border. Clock, effects and bonuses are linear in the
step length.

## Frequencies

| | How often |
|---|---|
| Player, contacts, percent, chaser, digger, capture test | once per step; the player's cell logic once per cell |
| Balls, mines | every 2 ms of step time |
| Fire | every 17 ms of step time |
| Key state and key queue | once per step, one key from the queue |
| Score loss | every 1 000 ms of step time |
| Music fading | once per picture, by the raw frame time |

The menus use another clock (0x40E6F0): the last frame time alone, at most 100 ms, without the speed factor.

## What this means for the host

- Feed the guest with a clock that advances by a fixed, even number of milliseconds per step and draw between two steps.
- 8 ms (125 steps per second) gives whole steps at the default speed option. With option 0 it becomes 6 instead of 6.4, 94 percent of
  the nominal speed. 10 ms gives exactly 8, and with the default 10. Every even value from 6 upwards keeps balls and player in proportion
  at factor 1.
- An odd result, for example 7 ms from 8 ms at factor 0.9, makes balls and mines 14 percent faster than the rest. That is original
  behaviour, but it is a reason to keep the speed option at its default in recorded comparisons.
- A step below 6 ms never ends in `FrameClock` if the simulated clock advances only once per picture (inferred).
- Changing the step length changes the start of the player and the random sequence. It belongs into the header of a replay.
