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
- Mines sound at most every 50 ms and broken cells at most every 20 ms by the Windows clock (`GetTickCount`), not by the step length. The native game uses its own clock for it, which moves by the step length.
- Events come from the calls (code). They were not compared by ear with the original.

## This application

The native game only reports sounds, volumes and places (`src/engine/sound.h`); it never hears what becomes of them, so it behaves the same whatever is heard.
`src/app/sound_output.h` makes them audible in two ways that always run side by side. What reaches the device is a choice:

| Output | What is heard |
|---|---|
| Original | the original's mix, rewritten (`OriginalMixer`), 22 050 Hz and 8 bits, through SDL 3 |
| Clean | the same sounds, mixed again at the device's own rate in 32-bit float |
| Headphones | Clean, with a computed head in place of the left and right level |

### How Clean works

`SceneSound` in `src/app/sound_output.cpp` hands the game's sounds to the mixer in `runtime/axy-runtime/audio/scene.cpp`.

- Single sounds are events with a time. Loops and music are a state, read from the engine's sound board once per picture. Fast play therefore cannot pile anything up: at most 64 single sounds at once, at most four starts of the same sound within 20 ms, nothing that is more than 250 ms late. The original has no such limits.
- Levels follow the engine's formula, including its highest level (85 of 64), but are not rounded to whole levels.
- The recordings hold frequencies up to 11 025 Hz. The original's output repeats them mirrored above that; Clean does not (more than 50 dB lower at the tested tones).
- Loops and music continue at their end with their beginning, without a gap. Sounds begin, end and pause with short fades of 0.5 to 8 ms.
- A limiter with a ceiling of 0.95 replaces the original's clipping. It changes nothing below that. When very many loud sounds meet, Clean is therefore quieter than the clipped original.
- Sounds are heard sooner. The original adds 63 ms of its own and starts sounds only at the 40 ms steps of its mixer; Clean adds one request of the device and keeps the distances between sounds.

### Headphones

A sound with a place reaches the far ear later (up to 0.66 ms, a head with a radius of 8.75 cm) and duller, computed from a rigid sphere; no measured data. Low tones are nearly equally loud at both ears, high tones differ by more than 12 dB at the side. Front and back sound alike, as in the original. Music and sounds without a place stay as in Clean.

### Volumes, pause and devices

The application's separate volumes for music and effects are multiplied into the game's own before mixing, in both ways (`SliderVolumes`). The options of the game are not changed by them.

The output can be changed while the game runs; it fades out and in again within about 20 ms. SDL follows the system's default device. If a chosen device disappears, the default one takes over, and the chosen one is used again when it returns. After going back to a checkpoint, loops and music go on where they were at that time.

### Evidence

The native mix was compared with the original's as part of the port: 12 million bytes without a difference (`port-status.md`). `tests/native/test_sound.cpp` tests both ways with
made-up sounds.

Clean against the original's own mixer, run on 24 December 2026 in the reference, all six builds, SDL's dummy driver (`tests/audio/original_test.cpp`):

- For ten calls (without a place, left, right, far, behind, too near, a loop at two places, music) every sample that the original's mixer added is explained by one whole level. The level given to Clean differs by at most the rounding: half a level for sounds with a place, less than one for the others, which the original cuts.
- Music and loops: the position given to Clean is the one in the original's buffer. Single sounds: distances agree within the original's 40 ms steps.
- 1 500 steps at unlimited speed with each output: the game's memory is the same, apart from the variables of the engine's sound code.

Recorded with SDL's disk driver, one build: loudness of the same scene, in steps of 50 ms, agrees between Original and Clean for the five seconds in which a loop or the music sounded alone. In the second before, with many loud sounds at once, Clean was about 2 dB quieter.
- Without the music files Clean is silent where the original is, and the game runs on.

Not tested: real sound cards, a real change of the default device, and by ear. The head model has only been checked by its numbers.
