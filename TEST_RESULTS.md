# Test results

Measured on 24 December 2026 with the **native game**; nothing of the original program ran. Machine: Ryzen 7 5700X3D, 64 GB, GeForce GTX 1080 Ti
(driver 580.196.11), CachyOS, KDE Plasma on Wayland. Optimised build of the state just before commit `67f1488`; the level tours in five parts
come from a build one and a half hours older.

Other projects used the machine the whole time (load average 15 to 115 on 16 threads). That does not matter for right or wrong, equal state
and memory. It makes times worthless, so none are given as results. Windows were in a private desktop (`scripts/headless.sh`), sound went to a
dummy device. Edition: Milka English unless stated.

## Summary

| Area | Result |
|---|---|
| All 82 levels, all six editions | passed: 6 x 1148 checks, equal to the earlier tour of the original |
| Every mode played through, all six editions | passed |
| Two hours of game time per mode, without pictures | passed |
| Memory over ten minutes in the window | passed after a fix: memory grew before |
| Repeated starts, level loads, switches, damaged files | passed |
| Refresh independence in the real window | passed |
| Window with a virtual controller and with real key events | passed, after correcting one check |
| Input latency | **UNVERIFIED**: the machine was never quiet enough |

That the native game does the same as the original, function by function, is a separate proof: `docs/port-status.md`. The other automatic tests are
not part of this report.

## Levels

`airxonix-level-tour`: the program plays by itself through key presses and checks every step against the rules. In each edition 82 of 82 levels were
cleared, all 1148 checks passed, and all five modes were played from the first level to the closing sequence. The reports of all 82 levels are equal to
those the original gave for the same tour, in every edition. Details and the table of levels: `docs/level-compatibility.md`.

## Endurance

**Without pictures** (`scripts/soak.sh modes 2`): 900 000 steps per mode, which is two hours of game time. A second run over an eighth of the length gave
the same state hashes. Memory is the average of the second tenth of the run against the last tenth.

| Mode | Levels cleared | Equal hashes | Resident MiB | Private MiB | Threads | Open files |
|---|---|---|---|---|---|---|
| Easy | 298 | 112 of 112 | 43 -> 41 | 27 -> 25 | 4 -> 4 | 7 -> 7 |
| Classic | 289 | 112 of 112 | 42 -> 40 | 25 -> 23 | 4 -> 4 | 7 -> 7 |
| Modern | 270 | 112 of 112 | 42 -> 42 | 26 -> 28 | 4 -> 4 | 7 -> 7 |
| Hard | 252 | 112 of 112 | 43 -> 44 | 26 -> 27 | 4 -> 4 | 7 -> 7 |
| Extreme | 247 | 112 of 112 | 42 -> 43 | 26 -> 27 | 4 -> 4 | 7 -> 7 |

**In the window** (Enhanced High, 1280 x 720, vsync off, limit of 60 pictures per second, one mode after the other): passed after a fix.

| Run | Private memory, MiB | Threads | Open files | Video memory MiB |
|---|---|---|---|---|
| five separate runs of 110 s | each grew, from 220 - 253 to 303 - 333; the script's check failed five times | 15 | 67 - 69 | 396 - 433 |
| 590 s in one process, first | rose to 567 in 400 s, fell to 137, rose to 270 | 15 | 64 - 66 | 384 - 437 |
| 590 s in one process, second, with a probe in the allocator | rose to 659 at the end | 16 with the probe | 65 - 67 | 417 - 433 |
| 590 s in one process, with the fix | between 129 and 231 all the time | 15 | 64 - 67 | 386 - 403 |

- The probe showed memory in use rising from 65 to 515 MiB, with only 7 to 46 MiB free inside the allocator. So this is memory the program holds.
- Cause: the picture of the clean counter digits changes with every new digit. Each version was enlarged like a texture of the game, and the ones that
  were replaced before they were finished stayed in memory, 8 MiB each. The same pictures filled the cache directory, 5.5 GB on this machine, because
  the limit in the settings was never handed to the renderer. Now that picture is not enlarged, replaced requests are dropped, and the limit holds, also
  for what is already there. Two tests cover this.
- With the fix, resident memory rose from 273 MiB after one minute to 300 MiB after ten. To see whether that ends, the same was run without a window
  about seven times faster than real time: 309 MiB after 45 s and 310 MiB after 115 s.
- The ten minutes were run in six turns of 100 s, because the graphics card is shared. Between two turns the program was stopped, not ended.

## Repeats

| What | Result |
|---|---|
| 50 starts and exits (two runs of 25), about half ended by a signal | all left with status 0, no temporary directory left |
| 100 levels loaded in one session, all 82 levels among them | right level every time; resident memory 220 MiB after 10, 224 MiB after 100; 14 threads, 69 files, 192 MiB of the renderer's video memory throughout |
| Vulkan and OpenGL, Classic and Enhanced, one start each | passed |
| While playing: 39 switches of Classic/Enhanced, 12 of the window mode, 12 sizes, focus taken 12 times by another window | same state hashes as an undisturbed run |
| 33 cases of missing, damaged, unreadable and read-only configuration, saves and cache | each starts level 1 or ends with a message; no crash |

Eight earlier cases with a damaged `setup.bin` or `registry.ini` are gone: the native game reads neither file.

## Refresh independence in the window

One recording of 5 000 steps (Extreme) played in the real window with limits of 30, 60, 144, 240 and no limit: the 19 recorded state hashes agreed each
time and the hash of the last step was the same in all five. Pictures really shown per second: 30, 60, 144, 236, 749.

## Window tests

`window.real_input` passed. `window.controller` failed at first and passed after a correction of the test. It pulls the controller out while a direction
is held, and looked at the direction the craft flies in. Over open ground that direction rightly stays until the next key. The test now looks at the key itself.

## Input latency

**UNVERIFIED.** The numbers count only below a load of 12. The test waited half an hour for that; the load stayed at 15 to 30. The two short latency tests of
the automatic suite passed: they show that every key event arrives in a picture, their times are not results. The parts are known from the code:

- until the window loop reads the event: up to one picture;
- until the next step begins: up to one step (8 ms);
- the game takes notice of a key one step after it arrives, like the original (another 8 ms);
- smooth pictures show the game one step plus the computing time later; low-latency and Classic show the newest step;
- the way from the finished picture to the screen is not covered by the test.

## Not run

- latency on a quiet machine; the other results of this file were not repeated after the memory fix, except the renderer, presentation, editor and
  application tests (139, 0 failed, 5 skipped)
- ray tracing over a longer time, and the self-test (`--self-test`), with the native game
- steps other than 8 ms with the native game's level tour
- a real controller, real loudspeakers, other graphics cards, a Steam Deck, a real suspend and resume
