# airxonix-native — working agreement

A native Linux port of AirXonix 1.37 (AxySoft, 2001/2002) for owners of the original. `goal.md` is the specification (private, not in Git);
its section 0, the native port rule, overrides the rest. Forked from the sibling project `../AxySnake` at `5aeaf5a`, GPL-3.0-or-later.

## Where the project is going (decided by the user on 2026-12-24)
**The game itself is rewritten as readable C++26, function by function, and proven equal to the original.** The finished game contains no PE
loader, no 32-bit code, no emulated Win32, DirectX or COM, and nothing of the original program; it reads only the user's data. Not a port:
static recompilation, translated or pasted decompiler output, embedded original bytes, stubs, guessed behaviour.
- `src/engine` is AxySoft's engine written anew, `src/game` the game, `src/data` the extraction of the user's data at import. `game::Game` is a
  value: input in, one picture out, a checkpoint is a copy. `docs/port-status.md` counts what is rewritten and what is proven.
- Until the last function is replaced, `airxonix-native` still runs the original program through `runtime/axy-runtime/{guest,win32,proton}`.
  README, reports and `docs/port-status.md` say so plainly. Afterwards these parts are a **development-only reference** (`src/reference`,
  `AXY_BUILD_REFERENCE`) that no shipped program links.

## How the original runs today, and as the reference
`program.exe` (game and engine in one image, fixed base 0x400000) is mapped into our 64-bit process and runs through a
32-bit code segment (`guest/`). Everything it imports is native C++ (`win32/`). Direct3D 7
calls and the engine's own scene calls are recorded into a `gfx::Frame` (`gfx/frame.h`) on the guest thread; the main thread
renders frames with Vulkan or OpenGL, interpolating between simulation steps. The guest's main thread sees a simulated clock
that advances by a fixed step per frame, so the simulation is deterministic and independent of the display.

## Rules for native code
- **Understand, then write.** Read the function in `.local/re/readable/**` (private decompiler listing, named), the documents, and where they are
  unclear the instructions (`zword`, `instructions_at`). Then write what it *means*: loops over balls, not pointers with offsets; one
  function for what the original repeats in eight screens. Never paste listing text. No `goto`, no names from the decompiler, no magic number
  without a name or a comment when its meaning is not obvious.
- **Exact.** Same results to the last bit, same order of random numbers, sounds, state changes and draws. Bugs of the original that a player can
  notice stay, with a comment. `src/engine/numbers.h` explains the arithmetic: `float` operations in the original's order; constants held as 64-bit
  doubles go through `engine::multiply(a, 0.0015)` and its neighbours; the listing's `float10` marks values still in the x87 unit.
- Memory accidents of the original (a trail of 513 cells) are not reproduced; say so in `docs/port-status.md`.
- Comments say what a reader must know, in the words of the game. An address is only written once, as `// 0x4147a0` at the function it belongs to.
- **Proof before "done".** A function counts as proven when the harness in `src/reference` has compared it with the original over real play
  (state, random numbers, sounds, draws) without a difference. Until then it is "written".

## Layout and ownership
| Path | Purpose |
|---|---|
| `runtime/axy-runtime/core` | log, XDG paths, case-insensitive lookup, INI fields |
| `runtime/axy-runtime/guest` | guest memory, PE loader, thunks, threads, hooks, snapshots |
| `runtime/axy-runtime/win32` | native implementations of the imported Windows and DirectX 7 APIs |
| `runtime/axy-runtime/gfx` | frame contract, recorder, reference rasteriser, frame files |
| `runtime/axy-runtime/proton` | hooks on the AxySoft engine; addresses only in `EngineMap` |
| `runtime/axy-runtime/renderer` | `renderer.h` contract, Vulkan and OpenGL backends, shaders |
| `runtime/axy-runtime/audio`, `installer` | SDL3 mixer; media identification, extraction, manifests, repair |
| `src/engine` | the engine written anew: numbers, meshes, canvas, text, panel, textures, keys, clock, sound |
| `src/data` | extraction of the user's data from `program.exe` at import, the native data file |
| `src/game` | the game written anew: world, simulation, flow, models, resources; still also the adapter of the reference (`adapter`, `builds`, `*_state.h`) |
| `src/reference` | development only: the original as a judge. Reads its state into native types, compares functions and whole runs |
| `src/presentation` | what Enhanced adds: surface tags, lights, meshes, effects, HUD placement |
| `src/app` | `airxonix-native`: window, timing, input, replays, diagnostics |
| `src/launcher`, `src/editor` | Qt 6 launcher and import wizard; inspectors and level editor |
| `tests/<module>` | GoogleTest, synthetic fixtures only; tests on the real game are skipped without `AIRXONIX_GAME_DIR` |
| `.local/` | **ignored**: original data, captures, decompiler output, frame dumps |

Nothing under `runtime/axy-runtime` may name or special-case AirXonix; games differ through options, maps and adapters.

## Editions
All six known builds are the same 1.37 program with small shifts. `src/game/builds.*` holds one row per build. Reference build for every
address written in documents and code: **Milka English** (`.local/extracted/milka_ENG/app/program.exe`, SHA-256 `444d8f32885c6f24…`).
Others: `iso_setup` (Greenstreet CD, 2001) and `milka_{BOS,KRO,SER,SLO}`. Never write an address of another build without saying so.

## Reverse engineering
- **zword is the primary tool** (eval namespace `zword`, or `mcp-zword` in bash). Files: `path="airxonix/program-milka-eng.exe"`, also
  `program-iso.exe`, `program-milka-{bos,kro,ser,slo}.exe`. Its store is shared by all agents.
- **Name everything in human-readable words, in zword itself**: functions, parameters, locals, globals, structures and fields
  (`zword.invoke_tool(name="annotate"|"define_types"|"apply_type", arguments={…})`). No `FUN_…`, `sub_…`, `DAT_…`, `local_8`, `v3` may remain in
  anything we publish or in names we choose. Say what a thing *means* (`ball_velocity_x`), not what it is (`float_table_2`).
  Functions `snake_case` verbs, globals `snake_case` nouns, types `PascalCase`; engine functions keep AxySoft's exported `PascalCase` names.
- Check `annotations` for an address before naming it; names are unique. Uncertain names end in `_maybe` and carry a comment.
- A Ghidra dump for cross-checking: `.local/re/ghidra-milka-eng-{decomp.c,index.txt,strings.txt}`. x87 code: trust the instruction bytes
  over either decompiler.
- The registration check is off limits: recognise it, name it, leave it alone. No bypass, no key, no credentials in code, logs or documents.

## Hard rules
- Never commit or copy into tracked files: game executables, archives, art, sound, text, level data, decompiler output,
  registration data. Describe formats and addresses in your own words.
- Originals (`*.zip`, `.local/original`, `.local/extracted`, sibling projects) are read-only.
- No fake results: a check that did not run is SKIPPED or UNVERIFIED, never PASS.
- Other projects run on this machine. Stop only processes you started, by PID or by your own WINEPREFIX; never `pkill`/`killall` by name.
- GPU: everything that opens a renderer runs through `scripts/gpu.sh <command>` (one job at a time, 120 s). No loops at 4K. Builds with at most `-j4`
  while several agents work, and no build next to a GPU measurement.
  "The GPU did not finish a frame", `VK_ERROR_DEVICE_LOST` or `VK_ERROR_INITIALIZATION_FAILED` means stop: no retry, check
  `journalctl -b | grep 'graphics reset'`, report.
- Scratch files go to `.local/tmp/<your-name>/`, never to fixed names in `/tmp`. Use your own build directory `build/<your-name>`.
- No sound on the user's speakers during tests: `SDL_AUDIO_DRIVER=dummy`. No windows on the user's desktop: `scripts/headless.sh` or offscreen.
- Only edit files you own. Needed change elsewhere: tell the owner or the lead. No `git add`, `git commit`, `git stash`, `git checkout`: the lead commits.
- Long tool output is cut: redirect it to a file and read that with a line range and `:raw`.

## Conventions
C++26, GCC and Clang, `-Wall -Wextra` clean. Namespaces `axy` (runtime) and `airxonix` (game). `snake_case` functions and
variables, `PascalCase` types, `kName` constants, 4-space indent, `#pragma once`. Whole words for names with a scope larger than a few lines.
No exceptions across module borders; return a value plus an error string. Comment only what the code cannot say (invariants, original
behaviour with its address). Each module is a static library with its own `CMakeLists.txt`.

## Trying things
`build/<dir>/src/app/airxonix-probe <game> <save> <last tick> shot:<tick>:<file.ppm|file.frame> key:<tick>:<vk>` runs the game
without a window at full speed.
