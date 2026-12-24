# Replays, ghosts and checkpoints

A replay contains input, not pictures: the original game is played again with the same keys at the same steps.

## File (`*.axyreplay`, text)

1. `AXYREPLAY 1`
2. one line of JSON: game, edition (`Build::id`), step length, screen height and shape, start value of the clock, sound on or off, number of steps, last
   mode, level and score, profile name, the text of a custom level, the player's `gameinf.bin` and `hscore.bin` at the beginning (hex),
   and marks (level, capture, bonus, score, death, time over, clear) for the timeline in the editor
3. `<step> K <key> <0 up, 1 down, 2 repeated> <scan code>`, `T <text, hex>`, `H <state hash>`
4. `<steps> E <number of records>`; a file without it was cut off and is refused

The two save files belong to the input: options (speed, keys) and the high-score table change what happens. They are the user's own and
contain no part of the game, but **the names in the high-score table and the profile name are readable by anyone who gets the replay**.
`setup.bin` has a private part and is never stored; its settings are given by this program and are the same in every run.

Replays may come from strangers. Only those two file names with at most 64 KiB, known keys, and a custom level that passes the level
checks are accepted. Playback happens in a temporary directory that is deleted afterwards: watching one never changes a profile.

## Why it stays in step

The game is deterministic when time and input are given (`simulation-analysis.md`): one random generator, a simulated clock with a fixed
step. Every 250 steps a hash of the game's writable data is recorded and compared during playback; the first difference is shown as
"diverged". Three ranges are left out (`src/game/state_hash.cpp`): the engine's sound state, which its mixer thread writes in real time,
the volumes next to it, which are the listener's own choice, and the measured processor speed with the C runtime's calendar.

What would break a replay, and what is done: another edition, or another game (refused), another step length or screen shape (taken from
the file), a new version of this program that delivers input differently (`Replay::kVersion`).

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

`runtime/axy-runtime/guest/snapshot.cpp` copies, on the guest's main thread between two steps: all committed guest memory, the thread's
registers, FPU state and the part of the host stack that belongs to its calls, and host state that mirrors the guest (clock, keys, queued
messages, Direct3D state, sound voices). Other guest threads are held at a safe point meanwhile. A recording is cut back to the restored
checkpoint, so its file shows one unbroken run.

Verified in `tests/app/test_session.cpp`: 1 500 further steps after a restore give the same state hashes as the first time; a recording
that contains a restore replays; outside practice mode the request is refused.

Limits: restoring across a change of music leaks about 1 MiB of address space each time; a checkpoint is lost when the program ends.
