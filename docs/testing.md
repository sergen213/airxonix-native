# Tests

```
scripts/build.sh                       # configure, build, run the tests that need nothing
scripts/test.sh --game DIR             # also the tests on your own copy of the game
ctest --test-dir <build> -N            # list
```

A test that lacks something is reported as skipped, never as passed. No test plays sound on the speakers, and windows open only on a private invisible desktop
(`scripts/headless.sh`).

## Your copy of the game

| Variable | Meaning |
|---|---|
| `AIRXONIX_GAME_DIR` | folder with `program.exe`; `scripts/test.sh --game` sets it |
| `AIRXONIX_GAMES_DIR` | folder with several copies, at most three levels down; tests that compare editions run once for each known build they find |
| `AXY_MEDIA_DIR` | folders with your archives and installers, for the tests of the import |

The copies are only read. Everything a test writes goes to a temporary folder.

## What is where

| Folder | Subject | Needs the game |
|---|---|---|
| `tests/native` | the native engine, game and data file, with made-up data; the data of every edition | partly |
| `tests/core`, `installer`, `renderer` | the shared runtime, with made-up data | partly: imports of real media |
| `tests/game`, `app`, `launcher`, `editor`, `presentation`, `audio` | levels and file formats, and the modules in `src` | partly |
| `tests/game_runs` | a tour of the native game through all levels, takes minutes, label `slow` | yes |
| `tests/stability` | latency, level loads and damaged files in a real window, label `slow` | yes |

Only in a build with `AXY_BUILD_REFERENCE=ON`:

| Folder | Subject | Needs the game |
|---|---|---|
| `tests/reference` | the native game against the original: functions one by one, the whole game picture by picture, in every edition | yes |
| `tests/original` | the original program on the reference runtime, and its rules | yes |
| `tests/runtime` | the runtime that runs the original | no |
| `tests/audio/original_test.cpp` | the original's mixer | yes |
| `scripts/reference-suite.sh` | the original under Wine against the original on the reference runtime | yes, and Wine |

## Native game against the original

```
scripts/build.sh --preset linux-reference --no-test
scripts/test.sh --preset linux-reference --game DIR
```

runs all of them. For a change in `src/game` or `src/engine` the programs themselves say more. They need no window and no GPU:

```
build/linux-reference/src/reference/airxonix-shadow DIR --only <function or package>     # while writing a function
build/linux-reference/src/reference/airxonix-lockstep DIR --all-modes --menus            # before it is done
build/linux-reference/src/reference/airxonix-canvas-stream DIR --menus                   # after a change in drawing or textures
```

**Lockstep** gives the native game and the original the same clock and the same keys and compares state, random numbers, sounds, written files and picture
after every step. Every change of behaviour must keep it at 0 differences, or be listed in [port-status.md](port-status.md) under
"Differences on purpose". `--dump FOLDER` writes both pictures of the first difference. All options, and how a new function or
variable is registered: `src/reference/README`.

The chain of proof: the original under Wine equals the original on our runtime ([reference-baseline.md](reference-baseline.md)), and that equals the native
game (lockstep). A real Windows computer was not available.

## tests/original

Each run is a forked child, because the program has a fixed address and its threads cannot be stopped.

**`test_host.cpp`** looks at the program from outside: start and menu, first level, captured scene against the engine's own projection and light, wide view, two equal
runs, keys, joystick, loss of focus, snapshot and restore, sound, only its own files written, profile kept, exit through the menu, missing program, and an unknown build that
must be refused before it runs.

**`test_rules.cpp`** checks the rules of the game on the original code. Either the test makes a field and calls functions of the program, or it plays a short
game with keys on a level of its own:

| Subject | Tests |
|---|---|
| Balls | turn one cell before a wall, corner and edge, hard and soft balls, border survives, exchange of velocities, odd steps |
| Capture | regions with and without a ball, several regions, one-column strip, corners do not connect, gap of one cell, digger |
| Numbers | percent and score formula, end of a level |
| Trail | capture across the field, opposite key, own trail, fire, rescue by closing the trail |
| Bonuses | effects, durations, surprises, collecting |
| Order | time over, a death in the winning step |
| Host | the same game with no wait, uneven waits and 240 pictures per second |

These tests hold the behaviour of the original, not a wish. If one fails, the reference runtime or an address is wrong, not the expected number.

State on 24 December 2026: all pass with all six builds. The expected values react to changes: four of them were altered on purpose and the tests failed.

## Adding a rule test

For the native game, `tests/native/test_simulation.cpp` has the examples. For the original, copy a test of the same kind in `test_rules.cpp`. `check` calls
functions directly after `begin(level)`; `run` plays: `in_play` is called before every step of play, `other_loop` after
pictures of other loops, `Player::finish()` ends the run. Use reference addresses from `src/reference/field_state.h`; `at<T>()` finds them in each build. A test
should take below one second.

## Comparing with Wine

After a change in `runtime/axy-runtime/guest`, `win32` or `src/reference/adapter.cpp`, `scripts/reference-suite.sh` tells within minutes whether the original still
computes the same on our runtime: existing recordings are used again, and only our side runs (23 s for all). See `reference-baseline.md`.
