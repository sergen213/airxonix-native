# airxonix-native — working agreement

Native Linux x86-64 host for the user's own copy of AirXonix 1.37 (AxySoft, 2001/2002). `goal.md` is the specification (private, not in Git).
Forked from the sibling project `../AxySnake` (`axysnake-native`, same author, GPL-3.0-or-later) at `5aeaf5a`; both games use AxySoft's engine.

## Architecture in one paragraph
`program.exe` (game and engine in one image, fixed base 0x400000) is mapped into our 64-bit process and runs directly through a
32-bit code segment (`guest/`). Everything it imports is native C++ (`win32/`): no Wine, no translated game code. Direct3D 7
calls and the engine's own scene calls are recorded into a `gfx::Frame` (`gfx/frame.h`) on the guest thread; the main thread
renders frames with Vulkan or OpenGL, interpolating between simulation steps. The guest's main thread sees a simulated clock
that advances by a fixed step per frame, so the simulation is deterministic and independent of the display.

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
| `src/game` | AirXonix adapter, builds and their addresses, guest state (`state.h`), levels |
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
