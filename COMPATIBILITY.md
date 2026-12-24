# Compatibility

The game is native C++; the original serves only as the judge during development (`docs/port-status.md`).

**Verified** = observed in a run or a test, last for the native game that contains nothing of the original program. **Implemented** = built, but the last proof needs something that was not available.

## Editions

| Edition | Import | Start, menus | All 82 levels cleared by the program | Tests on the original's rules |
|---|---|---|---|---|
| Milka CD, English (reference) | verified | verified | verified | verified |
| Greenstreet CD, English | verified, also from the truncated image | verified | verified | verified |
| Milka CD, Bosnian, Croatian, Serbian, Slovenian | verified | verified | verified | verified |
| Any other `program.exe` | recognised as unknown | refused with a message | – | – |

## Original behaviour

| Feature | Status | How it was checked | Known deviations | Source |
|---|---|---|---|---|
| Movement, trail, fire, capture, percent, score, lives, timer | verified | every function compared with the original over real play, whole games in lockstep, ten recordings equal to the last bit | a trail over 512 cells no longer damages other data | `src/game`, `docs/port-status.md` |
| Balls, mines, digger, chaser, ball-to-ball contact | verified | the same | none found | the same |
| Six bonuses | verified | the same, all placed in the player's way | none found | the same |
| Five modes, 82 levels, progression, end of a mode | verified | played by the program itself, `docs/level-compatibility.md` | none found | `src/presentation/autopilot.cpp` |
| Menus, options, controls, help, saving, loading, high scores | verified | key tours in lockstep with the original in all six editions, files compared byte by byte | none found | `src/game/flow_menus.cpp` |
| Classic picture | verified | every triangle equal to the original's, to the last bit; the renderer differs from the reference rasteriser by 0.03 of 255 on average | 24-bit colour; the original draws in 16 bits | `src/engine/canvas.cpp` |
| Sound effects, music, positions | verified by numbers | 12 million bytes equal to the original's mixer in every edition | not judged by ear | `src/engine/sound.cpp`, `src/app/sound_output.cpp` |
| Speed of the game | verified | simulated clock with an even step | the original loses up to 4 % at 60 pictures per second | `docs/timing-analysis.md` |
| Saves and scores of the original | verified | same files, same bytes | exchange with a Windows installation not tried | `docs/save-compatibility.md` |

## Platform

| Feature | Status | How it was checked | Remaining |
|---|---|---|---|
| Without Wine, Proton or the original program | verified | the native game plays with `program.exe` deleted after the import; the binaries contain no loader for it | – |
| Vulkan 1.3 | verified on NVIDIA 580 | 86 renderer tests, validation layers without messages | AMD, Intel |
| OpenGL 4.5 | verified on NVIDIA 580 and Mesa's software driver | the same tests | AMD, Intel |
| Wayland, X11 | verified in a private KWin | real key events, window size and mode changes | other desktops |
| Any refresh rate | verified | equal state at 30 to 240 and unlimited pictures per second | – |
| 16:9, 16:10, 21:9, 32:9 | verified in pictures | whole field visible, nothing stretched | 32:9 only with the software rasteriser |
| HDR | implemented | the path runs | no HDR screen here |
| Controllers | verified with a virtual one | whole first start, import and play | real devices |
| Steam Deck | implemented | 1280 x 800, touch and controller in tests | the device itself |

## Enhanced picture

| Feature | Status | Remaining or deviation | Cost at 1080p, High |
|---|---|---|---|
| Solid field with bevels, round balls, relief | verified in pictures | border at most 0.1 cell from the real one | in shading, 0.81 ms |
| Light from lamps, trail, bonuses, digger, chaser, fire | verified by picture difference | | in shading |
| Soft, contact and sphere shadows | verified by tests | | 0.60 ms |
| Ambient occlusion, indirect light | verified by tests | indirect light is a screen-space approximation without ray tracing | 0.30 ms |
| Mirrored planes, screen-space reflections | verified by tests | balls are hardly visible in the water, the field hides them | 0.34 ms |
| Ray traced shadows, reflections, ambient occlusion, indirect light | verified on a card without ray tracing units | ray queries on real units | RT High 5.84 ms in all |
| Trail, capture, bounce and explosion effects | verified in pictures | own random numbers, never the game's | small |
| Anti-aliasing: MSAA, SMAA, FXAA, TAA, supersampling; FSR 1 | verified by tests | | |
| Enlarged textures, 2x and 4x, cached | verified | | once per picture |

## Tools

| Feature | Status |
|---|---|
| Replays, ghosts, practice with checkpoints | verified on the real game |
| Custom levels and packs | verified in all editions |
| Resource, level, simulation and graphics inspectors | verified; the graphics page on Vulkan only |
| Profiles, backups, import of saves | verified |

The results behind this table: `TEST_RESULTS.md`.
