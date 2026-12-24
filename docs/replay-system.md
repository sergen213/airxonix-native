# Replays, ghosts and checkpoints

A replay contains input, not pictures: the game is played again with the same keys at the same steps.

## File (`*.axyreplay`, text)

1. `AXYREPLAY 2`
2. one line of JSON: game, edition (`Build::id`), step length, screen height and shape, start value of the clock (`clock_start`), sound on or off, number
   of steps, last mode, level and score, profile name, the text of a custom level, the player's `gameinf.bin` and `hscore.bin` at the beginning (hex),
   and marks (level, capture, bonus, score, death, time over, clear) for the timeline in the editor
3. `<step> K <key> <0 up, 1 down, 2 repeated> <scan code>`, `T <text, hex>`, `H <fingerprint of the state>`
4. `<steps> E <number of records>`; a file without it was cut off and is refused

The two save files belong to the input: options (speed, keys) and the high-score table change what happens. They are the user's own and
contain no part of the game, but **the names in the high-score table and the profile name are readable by anyone who gets the replay**.
A `setup.bin` in the profile is never stored: it has a private part, and the game does not read it.

Replays may come from strangers. Only those two file names with at most 64 KiB, known keys, and a custom level that passes the level
checks are accepted. Playback happens in a temporary directory that is deleted afterwards: watching one never changes a profile.

### Versions

| Version | Made by | Playback |
|---|---|---|
| 2 | the native game | checked against its fingerprints |
| 1 | development versions that still ran the original program | the same input is played. Its hashes were taken from the original's memory and are ignored, so nothing says whether the game went the same way. Files with a start clock of 65,536 or more may diverge |

Files of any other version are refused.

## Why it stays in step

The game is deterministic when time and input are given (`simulation-analysis.md`): one random generator, no clock of its own, a fixed
step. Every 250 steps a fingerprint of the state (`src/game/fingerprint.cpp`) is recorded and compared during playback; the first difference is
shown as "diverged". It covers random numbers, clock, options, high scores, progress, the field, player, trail, enemies, bonuses, particles, camera and
counters. Sound output and the volumes of the application are not part of it: they are the listener's own choice.

What would break a replay, and what is done: another edition, or another game (refused), another step length or screen shape (taken from
the file), a new version of this program that plays or delivers input differently (`Replay::kVersion` has to be raised).

## Use

`--record-replay [FILE]`, or "record every session" in the launcher; `--play-replay FILE [--seek STEP]`. While watching: Space pause,
Up/Down speed from 1/8 to 16, '.' single step, Esc leave. Seeking forward computes the skipped steps without drawing. Seeking backward
starts again from the beginning.

## Ghosts

The fastest cleared run of each level is kept as player positions over the time played in the attempt (`<data>/ghosts/<profile>`). With
`game.ghost` it is drawn as a short track of light. It exists only in the presentation; the game never sees it.

## Checkpoints

Only in practice mode, which has a profile of its own, so practice never mixes with real high scores. F5 or the left shoulder button
saves, F9 or the right one restores. One checkpoint, for the running session.

The whole game is one value (`game::Game`), so a checkpoint is a copy of it, made on the game thread between two steps (`Session::Checkpoint`). After
going back, keys that are held or released by then are brought into line with the player's fingers, and loops and music go on where they were at the
time of the checkpoint. A recording is cut back to the restored checkpoint, so its file shows one unbroken run.

Tests in `tests/app/test_session.cpp`: 1 500 further steps after a restore give the same fingerprints as the first time; a recording
that contains a restore replays; outside practice mode the request is refused.

Limit: a checkpoint is lost when the program ends.
