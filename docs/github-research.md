# Research: repositories

State of 2026-12-24. This file says what exists where. What we take is in [reusable-components.md](reusable-components.md);
facts about the original game are in [external-research.md](external-research.md).

**Licence**, read in each clone: **GPL** = GPL-3.0. **SA** = "source-available", all rights reserved by sergen213; copying into this
GPL project needs his consent. **none** = no licence file.

**Depth**: *source* = the files named here or in the component table were opened for this project. *survey* = the file list was
searched by subject; the remark comes from an earlier survey in [pizza2-native](https://github.com/sergen213/pizza2-native/blob/main/docs/github-research.md),
[iron-john-hawk-native](https://github.com/sergen213/iron-john-hawk-native/blob/main/docs/github-research.md) or axysnake-native.
Nothing was built or run. Shallow clones lie in `.references/`, which Git ignores.

## Direct relatives

| Repository | Commit | Licence | Depth | What it is for us |
|---|---|---|---|---|
| [axysnake-native](https://github.com/sergen213/axysnake-native) | `5aeaf5a` | GPL | source | The base of this repository: runtime, renderer, importer, launcher, packaging. Same engine |
| [pizza2-native](https://github.com/sergen213/pizza2-native) | `9308cd2` | GPL | survey | Where the guest runtime came from, which is now only in the development reference. Its renderer draws 2D pictures and does not fit |
| [iron-john-hawk-native](https://github.com/sergen213/iron-john-hawk-native) | `a907edf` | GPL | source | Same family. Better controller assignment, virtual controller for tests, image cache page, workflow checks |

Private sibling repositories were reviewed. Unpublished GPL-3.0 siblings on the author's computer were reviewed too; what they
offer is marked "unpublished sibling" in the component table.

## Repositories named by the specification

| Repository | Commit | Licence | Depth | Finding |
|---|---|---|---|---|
| [hotrod-native](https://github.com/sergen213/hotrod-native) | `1900dc56a4` | GPL | source | Bindings as text with conflict rules and calibration, `src/input/actions.h` |
| [golazo99](https://github.com/sergen213/golazo99) | `78052d0f60` | GPL | source | Waits for the real presentation of a picture; HDR10; ray-traced shadows and one bounce by ray query; AppImage update with checksum |
| [worldcup98-native](https://github.com/sergen213/worldcup98-native) | `568a634e17` | SA | survey | Sound through OpenAL; nothing beyond golazo99 for us |
| [openunderworld](https://github.com/sergen213/openunderworld) | `e21296b57c` | SA | source | Real planar reflections in both backends; AMD Anti-Lag; signed updates |
| [openanniversary](https://github.com/sergen213/openanniversary) | `441eda154b` | SA | survey | Nothing beyond hotrod-native |
| [sotr-native](https://github.com/sergen213/sotr-native) | `5126bf1866` | none | survey | Vulkan layer for another game: upscaling, generated pictures. Not applicable |
| [pusu-uyanis-linux](https://github.com/sergen213/pusu-uyanis-linux) | `990d65c359` | SA | source | Checks the error codes of raw CD sectors; ray-traced reflections; its "HDR" is tone mapping to SDR |
| [citroen-c4-robot-linux](https://github.com/sergen213/citroen-c4-robot-linux) | `c05095e9df` | SA | source | Ghost files of another game's own format; GPU time per pass; its "internal HDR" is SDR output |
| [kabus22-linux](https://github.com/sergen213/kabus22-linux) | `2b30b16639` | SA | source | Script that checks the frame limiter; virtual controller through uinput |
| [etiyami](https://github.com/sergen213/etiyami) | `3234fd6595` | SA | survey | Uninstall that removes only its own files |
| [toyota-trafik-oyunu](https://github.com/sergen213/toyota-trafik-oyunu) | `52d514669d` | SA | source | HDR through scRGB instead of HDR10 |
| [supercan-linux](https://github.com/sergen213/supercan-linux) | `65a5c4acb0` | SA | survey | Exact x87 results in rewritten code; not needed, the original code runs here |
| [ikv-linux](https://github.com/sergen213/ikv-linux) | `047bd84bd9` | SA | survey | Limits on time and size of an extraction |
| [joan-native](https://github.com/sergen213/joan-native) | `8709901dbf` | SA | source | Ray query for reflections, shadows and light probes, documented with its fallbacks |
| [bugs-bunny-time-linux](https://github.com/sergen213/bugs-bunny-time-linux) | `41f2348933` | SA | survey | Fixed step with interpolation; we have that |
| [openunderworld-editor](https://github.com/sergen213/openunderworld-editor) | `1110751ddc` | SA | survey | Catalogue on a worker thread, undo history |

The account holds no other port of an old Windows game that is public.

## Other people's AirXonix projects

Found with GitHub's search for "airxonix" on 2026-12-24. GitLab's project search found none. No native Linux version of the original was found.

| Repository | Commit | Licence | What it is | Use |
|---|---|---|---|---|
| [XSauroxPlayer/AirXonix-Revived](https://github.com/XSauroxPlayer/AirXonix-Revived) | `7910828a5a` | MIT | Windows `ddraw.dll` for the Italian build: any resolution, wide view, smoother clock | `NOTES.md` explains projection, status display, sea and menu backdrop on wide screens. Addresses belong to the Italian build |
| [dor2500/airxonix-hd](https://github.com/dor2500/airxonix-hd) | `4748c22b3a` | MIT | Windows `ddraw.dll` for an Israeli build of 1.37: Direct3D 11, new models, new enemies and bonuses | Second opinion on balls, mines, trail and field (`src/game.h`, `src/gameplay.cpp`); planar mirror of the floor (`src/render.cpp:792`). Its new gameplay is not wanted here |
| [tvarjo/airxonix360](https://github.com/tvarjo/airxonix360) | `fbdd7cb7b2` | WTFPL | Rewrite for the Xbox 360 with data from the user's copy | Accepts exactly our Greenstreet build (same SHA-256). `src/levels.h` describes the level record: cross-check only |
| [landmine111/AirXoniX-Recompiled](https://github.com/landmine111/AirXoniX-Recompiled) | `696c58545a` | none | Rewrite in C from decompiled code for Windows and browsers | **Do not use.** No licence, decompiler output, and original pictures, sounds and music inside |
| [shoko64/AxyTool](https://github.com/shoko64/AxyTool) | `f145a8b5ba` | none | Viewer and editor for picture packs | None; our own reader covers the format |

The remaining hits describe themselves as new games with the same idea and were not opened, except for one. Repositories that only hold
the original programs are not listed and were not kept.

## Outside projects named by the specification

| Repository | Commit | Licence | Judgement |
|---|---|---|---|
| [SDL](https://github.com/libsdl-org/SDL) | `1c9049e0e8` | zlib | In use (3.4.18). It reports the desktop's HDR white level and headroom, which we do not read yet |
| [VulkanMemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | `0f1a757da5` | MIT | In use |
| [FidelityFX-FSR](https://github.com/GPUOpen-Effects/FidelityFX-FSR) | `a21ffb8f6c` | MIT | FSR 1, in use |
| [FidelityFX-CACAO](https://github.com/GPUOpen-Effects/FidelityFX-CACAO) | `0ddca95e67` | MIT | Not better for us: `ambient.comp` already searches horizons (GTAO), adds a light bounce and works in both backends |
| [Vulkan-Samples](https://github.com/KhronosGroup/Vulkan-Samples) | `6a38c1d909` | Apache-2.0 | For reading; no component |
| [cnc-ddraw](https://github.com/FunkyFr3sh/cnc-ddraw) | `279a057ee7` | MIT | Aimed at 2D games on Windows |
| [DDrawCompat](https://github.com/narzoul/DDrawCompat) | `41439665b9` | 0BSD | Works inside Windows' own DirectDraw |
| [dxwrapper](https://github.com/elishacloud/dxwrapper) | `4be432bb28` | several | Converts to Direct3D 9 on Windows |
| [DxWnd](https://sourceforge.net/projects/dxwnd/) | not cloned | not checked | Windows hook tool; only its forum was used |

The three wrappers and DxWnd need Windows or Wine. Our Direct3D 7 layer records the calls of one known program and is smaller than
any of them.
