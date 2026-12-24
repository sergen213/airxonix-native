# Tests

```
scripts/build.sh                       # configure, build, run the tests that need nothing
ctest --test-dir <build> -L game       # the tests on your own copy of the game, with the variables below
ctest --test-dir <build> -N            # list
```

A test that lacks something is reported as skipped, never as passed. No test plays sound on the speakers, and windows open only on a private invisible desktop
(`scripts/headless.sh`).

## Your copy of the game

| Variable | Meaning |
|---|---|
| `AIRXONIX_GAME_DIR` | folder with `program.exe` |
| `AIRXONIX_GAMES_DIR` | folder with several copies, at most three levels down; the tests in `tests/original` run once for each known build they find |

The copies are only read. Everything a test writes goes to a temporary folder.

## What is where

| Folder | Subject | Needs the game |
|---|---|---|
| `tests/core`, `runtime`, `installer`, `renderer` | the shared runtime, with made-up data | no |
| `tests/game`, `app`, `launcher`, `editor`, `presentation`, `audio` | the modules in `src` | partly |
| `tests/original` | the original program on the runtime | yes |
| `tests/game_runs` | a tour through the levels, takes minutes, label `slow` | yes |
| `scripts/reference-suite.sh` | the original under Wine against the native version | yes, and Wine |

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

These tests hold the behaviour of the original, not a wish. If one fails, the runtime or an address is wrong, not the expected number.

State on 24 December 2026: all pass with all six builds. The expected values react to changes: four of them were altered on purpose and the tests failed.

## Adding a rule test

Copy a test of the same kind. `check` calls functions directly after `begin(level)`; `run` plays: `in_play` is called before every step of play, `other_loop` after
pictures of other loops, `Player::finish()` ends the run. Use reference addresses from `field_state.h`; `at<T>()` finds them in each build. A test should take below
one second.

## Comparing with Wine

After a change in `runtime/axy-runtime/guest`, `win32` or `src/game`, `scripts/reference-suite.sh` tells within minutes whether the program still computes the same: existing
recordings are used again, and only the native side runs (23 s for all). See `reference-baseline.md`.
