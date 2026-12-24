# Test results

Measured on 24 December 2026. Machine: Ryzen 7 5700X3D, 64 GB, GeForce GTX 1080 Ti (driver 580.196.11), CachyOS, KDE Plasma on Wayland.
Commit `1705b91` plus the changes that are committed together with this file, release build. The game ran as the original program inside
the runtime ("runtime-hosted"). **The native version of the game needs all of this again.**

The machine was heavily loaded by other work the whole time (load average 50 to 140 on 16 threads). That does not matter for right or
wrong, equal state and memory. It makes times and frame rates worthless, so none are given as results.

Windows were in a private desktop (`scripts/headless.sh`), sound went to a dummy device. Edition: Milka English unless stated.

## Summary

| Area | Result |
|---|---|
| Automatic tests | full run by the lead: 616 tests, 0 failed after fixes, 8 skipped. After the changes below only these were repeated: application 20 passed, sessions 11 passed, renderer 85 passed and 4 skipped |
| All 82 levels, all six editions | cleared by the autopilot, see `docs/level-compatibility.md` |
| Against the original under Wine | see `docs/reference-baseline.md` |
| Ten minutes in the window | passed after a fix: memory grew before |
| Two hours of game time per mode | **not completed** |
| Repeated starts, level loads, switches, damaged files | passed after a fix |
| Refresh independence in the real window | passed |
| Self-test, two editions | 18 PASS, 2 UNVERIFIED (need a person), 0 FAIL, after correcting two checks |
| Input latency | **not measured**: the test exists, the machine was never quiet |

## Endurance

`scripts/soak.sh window`: real time, 1280 x 720, vsync off, limit of 60 pictures per second, the program plays one mode after the other.
Average of the second tenth of the run against the last tenth:

| Run | Resident MiB | Private MiB | Video memory MiB | Threads | Open files |
|---|---|---|---|---|---|
| Enhanced High, 10 min, before the fix | 494 -> 1 033 | 423 -> 961 | 426 -> 428 | 15 -> 15 | 68 -> 68 |
| Enhanced High, 10 min, after the fix | 331 -> 213 | 234 -> 145 | 426 -> 426 | 15 -> 15 | 69 -> 69 |
| Ray Tracing High, 3 min, after the fix | 336 -> 222 | 195 -> 151 | 427 -> 522 | 15 -> 15 | 69 -> 69 |

- Cause of the growth: the renderer used dropped meshes again in any order, and each kept the largest memory it ever had. Now one that
  fits is taken, and memory unused for 240 pictures is given back. A test fails on the old code.
- Video memory with ray tracing rose from 421 to 452 MiB, showed 592 MiB in two samples and was back at 452 MiB in the last one. Three
  minutes are too short to rule out slow growth there.
- **Two hours of game time per mode without pictures: not completed.** The runs were stopped three times (a time limit, the load of the
  machine, the change to the native game). They print their step count and state hashes only at the end, so neither the game time reached
  nor equality of two runs is known. Until they were stopped, modes Classic to Extreme ran about 50 minutes of real time each without a crash;
  average resident memory went from 47 - 49 MiB to 46 - 48 MiB, with 4 threads and 8 open files throughout.

## Repeats

| What | Result |
|---|---|
| 50 starts and exits, half ended by a signal | all left with status 0, no temporary directory left |
| 100 levels loaded in one session, all 82 levels among them | right level every time; resident memory 251 MiB after 10, 194 MiB after 100; 14 threads, 69 files, 192 MiB of the renderer's video memory throughout |
| Vulkan and OpenGL, Classic and Enhanced, one start each | passed |
| While playing: 41 switches of Classic/Enhanced, 13 of the window mode, 13 sizes, focus taken 13 times by another window | same state hashes as an undisturbed run |
| 41 cases of missing, damaged, unreadable and read-only configuration, saves and cache | each starts level 1 or ends with a message; no crash |

Defects found there and fixed:

- A damaged `gameinf.bin` led to a menu that could not start a game. Impossible values now get the original's default, possible ones are
  kept, the old file stays as `gameinf.bin.damaged`, and a notice tells it.
- A profile that cannot be written to lost scores without a word. Now there is a notice.

One latency run (low-latency, limit 240) hung without output for its full 120 seconds and was stopped by the time limit. It did not happen again in three
repeats of the same case. The cause is **unknown**; it may lie in the test program or in the window loop.

## Refresh independence in the window

One recording of 5 000 steps (Extreme) played in the real window with limits of 30, 60, 144, 240 and no limit: the 20 recorded state hashes
agreed each time and the hash of the last step was the same in all five. Pictures really shown per second: 30, 59, 138, 221, 909.

## Self-test

`airxonix-native --self-test --self-test-json` on Milka English and Milka Croatian: 18 PASS each. UNVERIFIED: `controller` and `audible_sound`,
which need a person. Two checks failed at first for a wrong reason and were corrected: `movement` did not allow for the original's rounding
to whole milliseconds, and `trail_effects` looked at a picture in which no trail was being drawn.

## Input latency

Not measured. `airxonix-display-check latency` follows a key event through the window loop and the step to the picture; `scripts/soak.sh latency`
runs it for smooth, low-latency and Classic at 60, 144 and 240 pictures per second. The parts are known from the code:

- until the window loop reads the event: up to one picture;
- until the next step begins: up to one step (8 ms);
- the original reads its keys before it handles the window messages, so a key acts one step later (another 8 ms);
- smooth pictures show the game one step plus the computing time later; low-latency and Classic show the newest step;
- the way from the finished picture to the screen is not covered by the test.

## Not run

- the two-hour runs to their end, and their comparison; latency; ray tracing for longer than three minutes
- the whole automatic suite after the last changes
- a real controller, real loudspeakers, other graphics cards, a Steam Deck, a real suspend and resume
