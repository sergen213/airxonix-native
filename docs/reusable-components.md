# Reusable components

State of 2026-12-24. Paths are inside the named repository at the named commit. Background and links: [github-research.md](github-research.md).

**Licence rule.** GPL-3.0, MIT and zlib code may be copied with its notices. **SA** (all rights reserved by sergen213) may be copied only
after he agrees to publish that part under GPL-3.0. "Unpublished sibling" means GPL-3.0 code of the same author that has no public
repository yet.

"Present code" is this repository, which began as axysnake-native `5aeaf5a`. Judgements come from reading; no candidate was measured here.

## Already in this repository

| Source | Files | Licence | Purpose | Adaptation for AirXonix |
|---|---|---|---|---|
| axysnake-native `5aeaf5a` | `runtime/axy-runtime/{core,audio}` | GPL-3.0 | Log, paths and files; mixer | Clean and Headphones outputs fed by the native game |
| same | `runtime/axy-runtime/gfx` | GPL-3.0 | Describes every picture twice, see [architecture-decisions.md](architecture-decisions.md); reference rasteriser | Filled in by the native engine |
| same | `runtime/axy-runtime/{guest,win32,proton}` | GPL-3.0 | Runs 32-bit code in a 64-bit process; Windows functions in C++. **Development-only reference**, not in the game | Hooks inside the executable instead of an import table; engine addresses of AirXonix; integer angles; other object header |
| same | `runtime/axy-runtime/renderer` | GPL-3.0; FSR 1 and SMAA inside are MIT | Vulkan and OpenGL renderer | Surfaces and lights of this game |
| same | `runtime/axy-runtime/installer` | GPL-3.0 | Import with staging, checksums and repair | Files and releases of this game |
| same | `src/{app,launcher,editor}`, `packaging` | GPL-3.0 | Window, launcher, editor, AppImage | Texts, controls, level format |

## Worth porting, in order of use

| # | Component | Source, file | Licence | Dependencies | Why it is better than the present code | Adaptation |
|---|---|---|---|---|---|---|
| 1 | Planar reflection | airxonix-hd `4748c22b3a`, `src/render.cpp:792-796`; openunderworld `e21296b57c`, `src/render/OriginalShading.cpp:765` (mirrored camera), `src/render/vk/VkRenderer.cpp:1379-1500` (pass) | MIT; SA | none | Rays through the picture cannot show what is outside it or the underside of a ball. One mirrored pass shows both without noise, on every graphics card | Write our own pass at half size in `frame_renderer.cpp`; blur by roughness; one plane at the height of the sea or floor. Needs the heights from the scene analysis |
| 2 | Dynamic resolution | unpublished sibling `63f912c`, `src/renderer/renderer.cpp`, `adapt_resolution` | GPL-3.0 | GPU times per pass | Present code has a fixed render scale and misses its targets at 4K. Six steps, a waiting time in both directions, so it does not pump | Our `Stats::gpu_ms` and `render_scale` exist; resets the history of temporal filters |
| 3 | Rule for a lost graphics device | unpublished sibling `1e754fb`, `src/app/loss_policy.h` | GPL-3.0 | none | Present code restarts the same enhanced picture up to three times in a row. This starts again with Classic and gives up after repeated losses within five minutes | Call from the recovery in `frame_renderer.cpp`; tell the user |
| 4 | Wait for the real presentation | golazo99 `78052d0f60`, `renderer/vulkan/src/vk_renderer.cpp:240-275`, `:1943-1964` | GPL-3.0 | `VK_KHR_present_id`, `VK_KHR_present_wait` | Present code samples time when drawing begins, so with vertical sync several pictures can queue up. Waiting keeps the queue at one picture and gives an even clock for interpolation | In `swapchain.cpp`; keep the 50 ms limit for hidden windows; fall back when the extension is missing |
| 5 | Controller and key assignment | iron-john-hawk-native `5bbbd13`, `src/input/{actions,controls,router}.*`, `src/launcher/controls_page.cpp` | GPL-3.0 | SDL3 | Present code can change three buttons and four directions. Here every action takes several keys, buttons, triggers or back paddles, and a button held across a change of screen does nothing | New action list; the output is a key code of the original |
| 6 | Virtual controller for tests | iron-john-hawk-native `68dffb7`, `src/input/virtual_pad.{h,cpp}` | GPL-3.0 | SDL3 | Test scripts can plug in an Xbox, PlayStation, Switch or Steam Deck controller without uinput or root rights | Commands into our probe and script runner |
| 7 | HDR values of the desktop | SDL `1c9049e0e8`, `include/SDL3/SDL_video.h:1581-1590` (`SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT`, `…HDR_HEADROOM_FLOAT`) | zlib | none | Present code assumes 203 and 1000 nits until the user changes them | Use as defaults; the user's own values win. Which compositors fill them in was not checked |
| 8 | Removal of colour steps | iron-john-hawk-native `68dffb7`, `src/enhance/enlarge.cpp` (`kSmoothing`, `kShade`, `kTint`) | GPL-3.0 | none | The game's textures have 5 or 6 bits per channel. Our enlargement keeps the steps in slow gradients; this evens them out within the error of the reduction | Put before `enlarge()` in `texture_cache.cpp`, raise `kEnlargeVersion` |
| 9 | Page for the image cache | iron-john-hawk-native `e01197a`, `src/launcher/cache_page.cpp` | GPL-3.0 | Qt 6 | The specification asks for it. The runtime has `clear_texture_cache()`, but no program calls it | Our cache folder and texts |
| 10 | Workflow checks | iron-john-hawk-native `a907edf` and `68dffb7`, `.github/workflows/{ci,appimage,release}.yml` | GPL-3.0 | GitHub Actions | These workflows pass on GitHub ([run](https://github.com/sergen213/iron-john-hawk-native/actions/runs/51540454982)); those we inherited failed there. Adds actionlint and one `SHA256SUMS` that the release compares strictly | Names. Keep our `UBSAN_OPTIONS`, which the source lacks. See "Inherited failures" |
| 11 | Update from the launcher | golazo99 `78052d0f60`, `launcher/src/updates.cpp` | GPL-3.0 | Qt Network, not bundled now | There is no update at all now. It finds the newest version without GitHub's limited API, checks SHA-256 and replaces the AppImage in one step | Only if the owner wants it; adds a library to the package |

**Inherited failures.** The first runs of axysnake-native `5aeaf5a` on GitHub show what this repository inherited, and what became of it:

| Run | Failure |
|---|---|
| [CI](https://github.com/sergen213/axysnake-native/actions/runs/51537836932), Clang | `Runtime.ThreadParameterAndTeb` crashed. Found and fixed here: detached guest threads used the page allocator's map after `exit()` had destroyed it (`guest/immortal.h`) |
| same, sanitizers | 16 renderer tests on OpenGL fail because of leak reports with Mesa's software driver and LLVM in their call stacks. Confirmed: they come from the EGL display that is deliberately kept open; suppressed for the driver libraries only |
| [AppImage](https://github.com/sergen213/axysnake-native/actions/runs/51537836981) | The image was built and passed its smoke test; then the source package failed because musl.libc.org could not be reached. `packaging/sources.json` now has two mirrors with the same checksum |

Later, if measurements ask for it:

| Component | Source, file | Licence | Remark |
|---|---|---|---|
| Rays without ray tracing hardware | unpublished sibling `63f912c`, `src/renderer/enhanced/ray_trees.cpp`, `src/renderer/shaders/rays.glsl` | GPL-3.0 | Would also give OpenGL traced light. Large; its shader walks trees with fixed step limits, which protects the graphics card |
| AMD Anti-Lag | openunderworld `e21296b57c`, `src/render/vk/AntiLag.hpp` | SA | Less delay on AMD only. No. 4 helps every vendor and comes first |
| Bindings with calibration | hotrod-native `1900dc56a4`, `src/input/actions.{h,cpp}` | GPL-3.0 | For real joysticks and wheels. No. 5 is closer to our case |
| Nero disc images (NRG) | unpublished sibling `ac69b41`, `src/installer/nrg.cpp` | GPL-3.0 | No AirXonix release in this format is known |
| List of graphics cards | unpublished sibling `1e161cc`, `src/launcher/graphics_devices.{h,cpp}` | GPL-3.0 | Shows ray tracing support before the game starts |

## Compared, and not better

| Subject | Compared with | Present code |
|---|---|---|
| ISO, BIN/CUE, MDS/MDF | importers of four siblings; pusu-uyanis-linux `990d65c359`, `src/importer.cpp:486-536` | `installer/archive.cpp` reads plain and raw sectors of 2352, 2368 and 2448 bytes, CUE sheets, MDS with MDF, and drives. The siblings add CD audio, which AirXonix does not use. Error codes of sectors add nothing where every known file has a SHA-256 |
| Ray tracing | golazo99 `renderer/vulkan/src/vk_rt.cpp`; joan-native `8709901dbf`, `docs/RAYTRACING.md`; pusu-uyanis-linux; an unpublished sibling | All of these need ray query. Ours falls back to the ray tracing pipeline and so runs on a GTX 1080 Ti. Not checked by us: cards with ray tracing units and any AMD card. joan-native reports ray query on RADV |
| Denoising | golazo99, `rt_temporal.comp`, `rt_atrous.comp` | Same structure as `temporal.comp` and `spatial.comp`; no reason to change without a picture that shows one |
| Frame limiter | golazo99 `renderer/include/f99/renderer/frame_pacer.hpp` | `Display::run` keeps even deadlines too and spins for 0.7 ms instead of 1.5 ms |
| HDR output | golazo99 `renderer/vulkan/src/vk_post.cpp`; toyota-trafik-oyunu `52d514669d`, `src/render/vk.cpp:601` (scRGB) | HDR10 with metadata, peak and white level exists |
| Controller in the launcher | iron-john-hawk-native, `src/launcher/gamepad.cpp` | Exists |
| Steam Deck | iron-john-hawk-native, `docs/steam-deck.md` | Preset, layout and pause exist. No project has been tried on a device |
| Replays and ghosts | citroen-c4-robot-linux `c05095e9df`, `src/game/Ghost.hpp`; toyota-trafik-oyunu `src/app/diagnostics.cpp` | Input replay with state hashes, and ghosts, exist. The ghost needs this game's craft and field instead of a snake trail |
| Texture enlargement | kabus22-linux `native/texture_pack.cpp`; an unpublished sibling's compute shader | Edge-directed, returns to the average of each original texel, cached by checksum. No AI model needed |
| Upscaling | FSR 3 in golazo99, joan-native and others; FidelityFX-CACAO for occlusion | FSR 1 and TAA run on both backends. FSR 3 brings binary shaders, Vulkan only, and more delay with generated pictures |
| Spatial sound | golazo99 `audio/src/mixer.cpp` (OpenAL) | The original's own mix is rewritten exactly, and Clean and Headphones have a mixer that follows its formulas; OpenAL would sound different |
| AppImage | openunderworld and others | Container build, content gate, licence and source collection exist |
