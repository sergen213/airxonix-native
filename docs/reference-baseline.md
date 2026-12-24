# Reference: the original program under Wine

How the unmodified `program.exe` (Milka English) was run and recorded, and how the same program in our own runtime compares with it.

**In this document "native" means the original program in our Linux runtime**, without Wine. That runtime was the first version of this project and is now the development-only
reference (`AXY_BUILD_REFERENCE`). What is shown here is that the reference can be trusted. The rewritten game was compared with the reference: `port-status.md`.

**Result:** in ten recorded runs the native game has the same state as the original after every picture, bit for bit: 37 140 steps with a
controlled clock, 3 958 with a real one. The first divergence was looked for and not found.

The reference is Wine 11.23 in software drawing (Mesa llvmpipe), not a Windows PC. **UNVERIFIED:** real Windows, a graphics card of the time, sound.
Pictures are in `visual-reference.md`.

## Method

One step depends only on the state before it, the frame times, the keys, and the clock in a few places. So both worlds get the same clock
and the same keys at the same steps, and then every value has to be equal.

| Part | Task |
|---|---|
| `tools/re/schedules/*.txt` | what happens at which step: step length, keys, pictures |
| `tools/re/reference_log.c` | Win32 program: starts the game as its debugger, stops it after every picture, stores its state |
| `scripts/reference.sh` | one recording: private desktop, own Wine prefix, copy of the game, no sound |
| `tools/re/reference_replay.cpp` | plays the same schedule natively and compares after every step |
| `scripts/reference-suite.sh` | all schedules, recording and comparison |

The file `program.exe` is not changed. In memory the recorder changes four things, listed in the head of its source: the returns of `RenderEnd` (0x405CF1,
0x405D2A, 0x405D63, 0x405D71) become breakpoints; `GetTickCount` and `Sleep` lead to a counter; schedules may write single words; and the draw calls and
vertex buffer locks of Direct3D can be switched off between pictures, because processor drawing takes 45 ms a step. The run `start-new-game`
draws everything and is equal as well.

What had to be controlled:

| Source of difference | How |
|---|---|
| Clock, frame times, start of the random generator | the counter starts at 60 000 and moves by the length of the step, as in the native runtime |
| Coarse `GetTickCount` | does not exist with the counter. In `real-clock` the recorded frame times are used |
| x87 precision | set by the program itself (0x408E50), in both worlds |
| Keys | posted as window messages between two steps |
| Quality options | the same in both start dialogs: 640 x 480, high quality, mipmaps, no sound |

## Compared

33 groups of values as they are: random state, step length, time, score, lives, percent, level, the whole field, rising heights, player (cells, position, speed
limit), trail, fire, balls, mines, digger, chaser, bonuses and signs, wall particles, input, camera, effects. In addition a checksum of each of the 376 pages of the
program's writable memory, and the loop that is running.

| Schedule | Content | Steps | Different |
|---|---|---|---|
| `start-new-game` | from the first picture through the menus into level 1, everything drawn | 1 400 | 0 |
| `life-lost-by-fire` | Easy 1: 5 captures, a trail on fire, a lost life, score bonuses | 4 048 | 0 |
| `hard-balls-uneven-steps` | Easy 4: soft and hard balls, 3 mines, obstacles; 13 captures, 69 steps with broken cells, slow bonus; steps of 6 to 50 ms | 4 278 | 0 |
| `chaser-and-digger` | Hard 1: 10 captures, the digger at work, a life lost by contact | 3 808 | 0 |
| `time-over` | Easy 1: time over, a contact, time over with the last life, game over | 4 588 | 0 |
| `all-bonuses` | Extreme 8: all six bonuses laid in the way of the player, chaser, digger | 3 148 | 0 |
| `own-trail-pause-save` | Easy 1: death by the own trail, pause, menu during play, saving | 3 515 | 0 |
| `last-level-done` | Easy 7 with steps of 7 ms; the group ends | 4 547 | 0 |
| `level-1-cleared` | Easy 1 played to 100 percent: 14 captures, time bonus, accelerator, the level's end, title of level 2 | 7 808 | 0 |
| `real-clock` | Easy 4 with the computer's clock: steps of 6 to 22 ms, 7 captures, 2 lives lost | 3 958 of 5 400 | 0 |

- `time-over` and `last-level-done` shorten the way: the schedule writes the remaining time, the lives or the required cells, in both worlds. `all-bonuses`
  writes the places of the bonuses. All others are played with keys only.
- In `real-clock` the menus take another number of steps, so the comparison starts at the first picture of the level start. There the native
  game takes over the recorded state once.
- Equal random numbers at the end mean that every random decision before was the same.

**Does the check notice errors?** Yes. One step of 12 instead of 8 ms makes 7 groups differ from the next step on; one key six steps later makes 25 differ.

**Memory pages.** 21 of 376 differ, always the same ones. A word by word comparison in the middle of a level shows 1 122 different words out of 385 024, and none
belongs to the game's state: addresses of allocated objects and of the stack, the list of display devices, `setup.bin`, handles, the C runtime's
tables and time zone, processor speed. The exception is the first finding below.

## Findings

1. **A character more in the queue.** The original translates keys into characters only while a name is typed (`bGetChar`, 0x409770). The native runtime
   always posts Enter, Escape, Backspace and Tab as characters too (`post_key` in `win32/user32.cpp`), so they lie in the engine's character queue (0x44B2AC).
   Every screen empties the queue when it starts to take keys, so no effect was seen. Not corrected: it belongs to the runtime.
2. **Wall particles belong to the state.** The number of free particles decides how many random numbers a broken cell draws. A comparison or a replay
   that starts in the middle must include them (0x547438). `real-clock` differed until it did.
3. **A frame of delay in pictures.** Wine presents from a second thread. A recorder that freezes the whole program gets the previous picture; this one lets
   the other threads run.

## Not covered

| Subject | State |
|---|---|
| Real Windows and a Direct3D 7 driver of the time | UNVERIFIED, no such machine |
| Sound, music, joystick | UNVERIFIED against the original; sound was off in all recordings |
| A trail closed while it burns | not in a recording; tested on the native side only |
| Loading during play, high scores, options | not in a recording |
| The other five builds | only natively (`tests/original`); the recorder knows the addresses of the reference build |
| Levels beyond the ones in the table | UNVERIFIED against Wine |

## Repeating it

```
scripts/reference-suite.sh <folder with program.exe> <build folder>          # all, about 15 minutes
scripts/reference-suite.sh <folder with program.exe> <build folder> time-over
```

Needs Wine, `i686-w64-mingw32-gcc`, KWin, Python. Recordings stay in `.local/reference`; they contain data of the game and must not be shared. A recording is used
again until its folder is deleted. Saved games for the schedules come from `tools/re/make_saved_game.py`.

The nested KWin uses the graphics card for its own output, so each recording takes its turn through `scripts/gpu.sh`. Do not set `KWIN_COMPOSE=Q` to avoid that:
the virtual output has no such mode and KWin ends. `level-1-cleared` slows down after step 5 200, from 3 to 135 ms a step; the cause was not looked for.

New schedules: `airxonix-reference-replay <game> <empty folder> <schedule> --trace <file>` writes the state of each step without a recording, 3 000 steps per second.
