# Sound

AirXonix 1.37. The files are identical in all six editions, and so is the sound index in `program.exe`. Formats: `resource-formats.md`.

## The original

- The engine mixes everything itself, in a thread that wakes every 40 ms: 22 050 Hz, stereo, unsigned 8 bit, into the primary buffer, or into a looping secondary buffer if that is refused.
  DirectSound3D, MIDI and compressed audio are not used. The code is the same as in AxySnake (22 of the audio functions match byte for byte after masking addresses).
- No resampling: one stored sample is one output frame.
- One music track, seven loop voices, and single effects that are mixed in once when they start.
- Volume of a group = 0 if the option is 0, otherwise option × 0.00075 + 0.25, so the slider never goes below a quarter (`kSound` 0x43CBC8, `kMusic` 0x43CBCC). Defaults: effects 1000, music 800.
- Position: `Play3DSound` and `Loop3DSound` take a world position. The listener is at the camera and looks the same way (pitch −302 of 2 048); start values `SetListenerParams(π, 1.5, 0.1)`.
- `SndPlay` has no position and plays on both channels.
- Pause and game menu fade both groups by their variables and stop the loop voices; leaving restores them.

## Music

| Track | Where |
|---|---|
| 0 | main menu, and after a game |
| 7 | information pages and the end of a group of levels |
| 0 to 9 | levels: `pick_next_music_track` (0x420D30) chooses by lot among those played least |

Ctrl+M during play changes the track (0x417800). During play and in the scene after the last level of a group the music moves between the speakers with the player: left and right factor 0.8 ± 3 × (player x − 0.5) (`SetMusicVolume`).

## Effects

`register_sounds` (0x420FB0) passes 53 tags to the engine; the position in that list is the number used in the calls. Lengths in samples, as played.

| Number | Tag | Length | Event |
|---|---|---|---|
| 0 | `min0` | 2560 | mine meets mine |
| 1 | `min0` | 2560 | mine turns back |
| 2 | `bol1` | 654 | ball hits a wall or the trail |
| 3 | `bol2` | 1988 | ball hits ball |
| 4 | `fire` | 21222 | player crashes, wreck |
| 5 | `fir1` | 11482 | explosion: trail burned, mine or chaser destroyed, start of the fall; level title leaves |
| 6 | `up01` | 15799 | area captured |
| 7 | `vint` | 40855 | engine of the player, loop (also behind the options) |
| 8 | `sfly` | 5543 | trail begins |
| 9 | `efly` | 15175 | player lands |
| 10 | `bon0` | 12003 | bonus taken: score |
| 11 | `bon1` | 18082 | bonus taken: time |
| 12 | `bon2` | 22426 | bonus taken: life |
| 13 | `bon3` | 23136 | bonus taken: slow |
| 14 | `fir1` | 11482 | bonus bursts |
| 15 | `bfly` | 34080 | bonus falls, loop |
| 16 | `bpop` | 8128 | bonus lands |
| 17 | `fir2` | 29076 | player falls, loop |
| 18 | `tick` | 20047 | less than 11 s left, loop |
| 19 | `bvzr` | 10827 | trail catches fire |
| 20 | `levl` | 51263 | level title |
| 21 | `clc1` | 1352 | menu: next line |
| 22 | `clc2` | 1480 | menu: confirm, leave |
| 23 | `comp` | 75595 | group of levels complete |
| 24 | `haha` | 46169 | game over, laughter |
| 25 | `game` | 51235 | level complete |
| 26 | `welk` | 17868 | welcome (start of the program) |
| 27 | `cow2` | 11593 | cell broken by a hard ball, four in turn |
| 28 | `cow4` | 11977 | cell broken by a hard ball, four in turn |
| 29 | `cow1` | 6062 | cell broken by a hard ball, four in turn |
| 30 | `cow3` | 12965 | cell broken by a hard ball, four in turn |
| 31 | `gove` | 17795 | "game over" |
| 32 | `life` | 12586 | "life" sign |
| 33 | `bonu` | 14577 | "bonus" sign |
| 34 | `beep` | 3026 | chaser beeps, once per pulse |
| 35 | `bour` | 1843 | digger breaks filled cells |
| 36 | `time` | 13456 | "time" sign |
| 37 | `slow` | 16315 | "slow" sign |
| 38 | `acce` | 20275 | "accelerator" sign |
| 39 | `out!` | 13238 | comment: life lost |
| 40 | `byeb` | 13844 | "bye bye" on exit |
| 41 | `strt` | 17299 | comment: level start |
| 42 | `lets` | 22287 | comment: level start |
| 43 | `aaaa` | 19334 | comment: life lost |
| 44 | `ohoh` | 11891 | comment: life lost |
| 45 | `yes1` | 13517 | comment: level complete |
| 46 | `cool` | 9882 | comment: level complete |
| 47 | `that` | 23675 | comment: level complete |
| 48 | `sur1` | 22646 | surprise taken |
| 49 | `whip` | 12512 | accelerator taken |
| 50 | `whip` | 12512 | – |
| 51 | `cmex` | 22303 | comment: level complete |
| 52 | `oyoy` | 4278 | comment: life lost |

- 0 and 1 are the same sample, 5 and 14 too, 49 and 50 too. No call with 50 exists.
- `levl` and `game` are played 2 000 samples shorter than stored (0x4098A0).
- Spoken comments (24 not included) follow the option "speech". Several variants take turns: life lost 39, 43, 44, 52; level complete 45, 46, 47, 51; level start 41, 42; broken cells 27 to 30.
- Mines sound at most every 50 ms and broken cells at most every 20 ms by the Windows clock (`GetTickCount`), not by the step length. A host with a simulated clock keeps this in step by itself.
- Events come from the calls (code). They were not compared by ear with the original.

## This application

The original mixer runs unchanged and its buffer goes to SDL 3 (`runtime/axy-runtime/audio`). Separate volumes for music and effects change the engine's two variables, because the mix cannot be separated afterwards; see `src/game/adapter.cpp`.
