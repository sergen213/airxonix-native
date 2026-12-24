# Level compatibility

What a real run of every level showed. The program `tests/game_runs/level_tour.cpp` drives the native game with the data of the user's own copy, without a
window: the autopilot (`src/presentation/autopilot.cpp`) plays through key presses, and the tour checks what the game does in each step.

    AIRXONIX_GAME_DIR=<folder with program.exe> airxonix-level-tour --markdown table.md --json table.json
    … --play-through 0,1,2,3,4      plays the modes from level 1 to the end
    … --lose 0                      lets the time run out until the game is lost

The full tour takes about five minutes on a quiet machine. No GPU and no sound output is used.

## Result

Native game, 24 December 2026, clock start 60 000, steps of 8 ms:

| Edition | Levels visited | Cleared by play | Checks | Every mode played through | Equal to the tour of the original |
|---|---|---|---|---|---|
| Milka English (reference) | 82 of 82 | 82 | 1148 PASS | 5 of 5 | 82 of 82 levels |
| Greenstreet English (`iso_setup`) | 82 of 82 | 82 | 1148 PASS | 5 of 5 | 82 of 82 levels |
| Milka Bosnian | 82 of 82 | 82 | 1148 PASS | 5 of 5 | 82 of 82 levels |
| Milka Croatian | 82 of 82 | 82 | 1148 PASS | 5 of 5 | 82 of 82 levels |
| Milka Serbian | 82 of 82 | 82 | 1148 PASS | 5 of 5 | 82 of 82 levels |
| Milka Slovenian | 82 of 82 | 82 | 1148 PASS | 5 of 5 | 82 of 82 levels |

- **Equal to the original:** the same tour had been run on the original program before the native game replaced it. For each level its report holds
  the number of games, lost lives, captures, steps, the best percentage, the time left, the bonuses, and how often each check had something to look
  at. All of it is the same, and so is the number of steps of the whole tour (495 386 in five parts, 507 135 in one piece). The Greenstreet
  comparison is with the tour in one piece, the four translated editions with the tour in parts, Milka English with both. The state hashes
  of the two programs are computed differently and cannot be compared; that every step has the same state is shown in `port-status.md`.
- **Play-through:** Easy 7, Classic 15, Modern 20, Hard 20 and Extreme 20 levels, one mode after the other, each from level 1 to its closing
  sequence in one game, then the high scores with a name, then the main menu. No level had to be started again. Final scores: 137 657, 348 271,
  517 317, 640 435 and 767 716 in all six editions. The original had given the same five scores (played with Milka English) in the same 273 857 steps.
- **All editions play alike:** the reports and state hashes of the six native tours are equal to each other.
- **Lost game** (Easy, Milka English): the time ran out three times. After the first two the round went on with 30 712 ms and one life
  less; the third led to game over, high scores, main menu and a new game with 3 lives and 0 points. The same as the original, in the same 18 949 steps.
- **Other step lengths** were only tried with the original: play-throughs with steps of 6, 10, 16 and 20 ms also reached the end of every mode tried
  (6 and 16 ms: Easy and Extreme; 10 ms: Classic and Extreme; 20 ms: all five).

## What the columns mean

PASS = observed at least once and always as expected. FAIL = observed and different. UNVERIFIED = nothing to observe in this run.

| Column | Checked |
|---|---|
| loading | the wanted level of the wanted mode runs; filled ground and the number of cells needed follow from the level record |
| picture | the first picture of play, drawn by the reference rasteriser: enough colours and objects. Not a comparison with the original's picture |
| player start | cell, lives, score, percent and time at the first step of play |
| enemy start | number, speed and kind of balls and mines, chaser, digger; no ball in filled ground |
| movement | never further in one step than the speed allows |
| capture | after a closed trail no trail cell is left, and every open area contains a ball or the digger |
| percent | follows from the counted cells, and the count from the field |
| timer | loses exactly the length of each step |
| score | points for cells by the level's difficulty, 50 points for each second |
| bonus | the effect of each collected bonus: points, time, life, slow, accelerator. The random effects of the surprise are not checked |
| life loss | the tour enters its own trail on purpose: one life less, trail gone, place and time as documented |
| restart | Backspace: lives, score, time, field and enemies of the start |
| completion | the level ends at 100 percent or more, with the right closing sequence |
| next level | the following level starts by itself; after the last level of a mode the main menu comes back |

"Games" counts how often the level was played: a level in which no bonus was collected is played again. "Lives lost" does not count the
one lost on purpose. "Time left" belongs to the last game.

## How the levels are reached

The tour fills in the progress the game itself uses to resume a saved game (mode, level, score 0, 3 lives) and asks to leave the round
(`tests/game_runs/travel.h`). The level table is not changed. The play-through needs none of this.

## Limits

- A computer plays. That a level can be cleared says nothing about how hard it feels.
- There is no comparison with a run under Windows. The expected values come from the level records and the analysed rules
  (`gameplay-analysis.md`, `territory-capture.md`, `collision-analysis.md`).
- Music, sound, and the pictures on a GPU are outside this test.

## Matrix (reference build)

Native game, tour in five parts. The tour of the original gave the same table.

| Mode | Level | Balls (hard) | Mines | Others | loading | picture | player start | enemy start | movement | capture | percent | timer | score | bonus | life loss | restart | completion | next level | Games | Lives lost | Time left | Remaining problems |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Easy | 1 | 2 (0) | 1 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 57.6 s |  |
| Easy | 2 | 3 (0) | 2 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 49.4 s |  |
| Easy | 3 | 3 (3) | 2 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 47.4 s |  |
| Easy | 4 | 4 (2) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 59.6 s |  |
| Easy | 5 | 6 (0) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 45.2 s |  |
| Easy | 6 | 4 (0) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 60.5 s |  |
| Easy | 7 | 6 (3) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 47.1 s |  |
| Classic | 1 | 3 (0) | 2 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 48.2 s |  |
| Classic | 2 | 3 (3) | 2 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 4 | 0 | 48.2 s |  |
| Classic | 3 | 4 (2) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 40.8 s |  |
| Classic | 4 | 5 (0) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.7 s |  |
| Classic | 5 | 5 (3) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 58.2 s |  |
| Classic | 6 | 8 (0) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 46.3 s |  |
| Classic | 7 | 5 (5) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 55.0 s |  |
| Classic | 8 | 6 (0) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 40.6 s |  |
| Classic | 9 | 6 (6) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 44.1 s |  |
| Classic | 10 | 5 (0) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 43.4 s |  |
| Classic | 11 | 6 (3) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 45.4 s |  |
| Classic | 12 | 6 (0) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 59.3 s |  |
| Classic | 13 | 6 (3) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 47.4 s |  |
| Classic | 14 | 6 (6) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 59.5 s |  |
| Classic | 15 | 7 (0) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 59.0 s |  |
| Modern | 1 | 2 (0) | 1 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 46.8 s |  |
| Modern | 2 | 3 (0) | 2 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 58.9 s |  |
| Modern | 3 | 4 (0) | 2 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 60.9 s |  |
| Modern | 4 | 5 (0) | 3 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 41.5 s |  |
| Modern | 5 | 6 (0) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 45.9 s |  |
| Modern | 6 | 3 (3) | 3 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 53.8 s |  |
| Modern | 7 | 4 (4) | 3 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 52.3 s |  |
| Modern | 8 | 5 (5) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.7 s |  |
| Modern | 9 | 6 (6) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 59.5 s |  |
| Modern | 10 | 4 (2) | 3 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 56.5 s |  |
| Modern | 11 | 6 (3) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.5 s |  |
| Modern | 12 | 5 (0) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 58.2 s |  |
| Modern | 13 | 6 (0) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 58.2 s |  |
| Modern | 14 | 4 (4) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 1 | 50.9 s |  |
| Modern | 15 | 6 (5) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 63.0 s |  |
| Modern | 16 | 6 (3) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 40.0 s |  |
| Modern | 17 | 7 (0) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 42.8 s |  |
| Modern | 18 | 6 (6) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 56.1 s |  |
| Modern | 19 | 6 (0) | 5 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 41.6 s |  |
| Modern | 20 | 6 (6) | 5 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 39.1 s |  |
| Hard | 1 | 3 (0) | 1 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 52.1 s |  |
| Hard | 2 | 3 (3) | 2 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 40.9 s |  |
| Hard | 3 | 3 (0) | 3 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.9 s |  |
| Hard | 4 | 5 (0) | 3 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 46.8 s |  |
| Hard | 5 | 6 (0) | 3 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 39.9 s |  |
| Hard | 6 | 7 (0) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.7 s |  |
| Hard | 7 | 5 (5) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 44.3 s |  |
| Hard | 8 | 6 (6) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 40.3 s |  |
| Hard | 9 | 7 (7) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 44.1 s |  |
| Hard | 10 | 6 (3) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 45.3 s |  |
| Hard | 11 | 6 (3) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 50.9 s |  |
| Hard | 12 | 6 (0) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 46.7 s |  |
| Hard | 13 | 6 (0) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 41.4 s |  |
| Hard | 14 | 5 (5) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 46.0 s |  |
| Hard | 15 | 6 (6) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 55.1 s |  |
| Hard | 16 | 7 (0) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 44.0 s |  |
| Hard | 17 | 6 (6) | 5 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.1 s |  |
| Hard | 18 | 6 (3) | 6 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 59.3 s |  |
| Hard | 19 | 6 (0) | 6 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 50.4 s |  |
| Hard | 20 | 6 (6) | 6 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 45.8 s |  |
| Extreme | 1 | 6 (0) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 56.4 s |  |
| Extreme | 2 | 6 (6) | 3 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 54.8 s |  |
| Extreme | 3 | 6 (3) | 3 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.2 s |  |
| Extreme | 4 | 6 (0) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 41.8 s |  |
| Extreme | 5 | 5 (5) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 50.1 s |  |
| Extreme | 6 | 6 (3) | 4 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 57.6 s |  |
| Extreme | 7 | 8 (4) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 39.1 s |  |
| Extreme | 8 | 6 (0) | 4 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 55.4 s |  |
| Extreme | 9 | 7 (7) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 2 | 0 | 56.3 s |  |
| Extreme | 10 | 7 (0) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 3 | 0 | 42.2 s |  |
| Extreme | 11 | 7 (3) | 5 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 51.5 s |  |
| Extreme | 12 | 5 (3) | 5 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 35.8 s |  |
| Extreme | 13 | 8 (0) | 4 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 40.7 s |  |
| Extreme | 14 | 7 (7) | 4 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.8 s |  |
| Extreme | 15 | 8 (4) | 4 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 48.5 s |  |
| Extreme | 16 | 7 (7) | 5 |  | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 43.8 s |  |
| Extreme | 17 | 7 (4) | 5 | chaser | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 37.0 s |  |
| Extreme | 18 | 7 (3) | 6 | digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 49.2 s |  |
| Extreme | 19 | 7 (0) | 5 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 35.8 s |  |
| Extreme | 20 | 6 (6) | 6 | chaser, digger | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | PASS | 1 | 0 | 22.9 s |  |
