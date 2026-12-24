# airxonix-native — working agreement

A native Linux port of AirXonix 1.37 (AxySoft, 2001/2002) for owners of the original. `goal.md` is the specification (private, not in Git);
its section 0, the native port rule, overrides the rest. Forked from the sibling project `../AxySnake` at `5aeaf5a`, GPL-3.0-or-later.

## What the project is (decided by the user on 2026-12-24, done)
**The game itself is rewritten as readable C++26, function by function, and proven equal to the original.** All 226 functions are written and
proven (`docs/port-status.md`). The game contains no PE loader, no 32-bit code, no emulated Win32, DirectX or COM, and nothing of the
original program; it reads only the user's data. It must stay that way. Not a port, and not accepted: static recompilation, translated or
pasted decompiler output, embedded original bytes, stubs, guessed behaviour.

## How the game runs
- **Import:** `src/data` takes pictures, sounds, texts and levels out of the user's `program.exe` and `music/29.mus`, read as files, and writes them to
  `airxonix.data` beside the music. The game never opens `program.exe`, except when that file is missing, damaged or of an older version, and
  for a copy that is used in place.
- **Game:** `src/engine` is AxySoft's engine written anew, `src/game` the game. `game::Game` is a value: keys and the length of the last picture
  in, one picture out. No window, loudspeaker or clock of its own; a checkpoint is a copy.
- **Application:** `Session` (`src/app/session.h`) calls `Game::step` on the game thread, always with the same step length, so the simulation is
  deterministic and independent of the display. The engine's `Canvas` describes each picture as a `gfx::Frame` (`gfx/frame.h`): the exact triangles
  of the original, and the same objects in the world. `Timeline` hands frames to the main thread, which renders them with Vulkan or OpenGL,
  interpolating between two steps.

## The reference: the original as a judge
Development only, built with `-DAXY_BUILD_REFERENCE=ON` (preset `linux-reference`); no shipped program links it. `runtime/axy-runtime/{guest,win32,proton}`
maps the user's `program.exe` (game and engine in one image, fixed base 0x400000) into our process and runs it through a 32-bit code
segment, with native C++ behind everything it imports. `src/reference` compares it with the native game; `src/reference/README` is the manual.

| Program | Compares |
|---|---|
| `airxonix-shadow` | function by function, at every call during real play |
| `airxonix-lockstep` | the whole native game beside the whole original, picture by picture |
| `airxonix-canvas-stream` | every drawing call, whole pictures, all texture pages |

**Every change of behaviour in `src/game` or `src/engine` must keep `airxonix-lockstep` at 0 differences, or be listed in `docs/port-status.md` under
"Differences on purpose".**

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
  (state, random numbers, sounds, draws) without a difference. Until then it is "written". That holds again after every change to it.

## Layout and ownership
| Path | Purpose |
|---|---|
| `runtime/axy-runtime/core` | log, XDG paths, case-insensitive lookup, INI fields |
| `runtime/axy-runtime/gfx` | frame contract, recorder, reference rasteriser, frame files |
| `runtime/axy-runtime/renderer` | `renderer.h` contract, Vulkan and OpenGL backends, shaders |
| `runtime/axy-runtime/audio`, `installer` | SDL3 mixer; media identification, extraction, manifests, repair |
| `runtime/axy-runtime/guest` | **reference only:** memory of the original, PE loader, thunks, threads, hooks, snapshots |
| `runtime/axy-runtime/win32` | **reference only:** native implementations of the imported Windows and DirectX 7 APIs |
| `runtime/axy-runtime/proton` | **reference only:** hooks on the AxySoft engine; addresses only in `EngineMap` |
| `src/formats` | readers for the user's files: `program.exe`, packs, saves; the known builds (`builds`); the catalogue of an installation |
| `src/engine` | the engine written anew: numbers, meshes, canvas, text, panel, textures, keys, clock, sound |
| `src/data` | extraction of the user's data from `program.exe` at import, the native data file, music files |
| `src/game` | the game written anew: world, simulation, flow, models, resources; custom levels; the fingerprint of its state |
| `src/reference` | **reference only:** the original as a judge. Runs it, reads its state into native types, compares functions and whole runs |
| `src/presentation` | what Enhanced adds: surface tags, lights, meshes, effects, HUD placement |
| `src/app` | `airxonix-native`: window, timing, input, sound output, profile files, replays, diagnostics |
| `src/launcher`, `src/editor` | Qt 6 launcher and import wizard; inspectors and level editor |
| `tests/<module>` | GoogleTest, synthetic fixtures only; tests on the real game are skipped without `AIRXONIX_GAME_DIR`. `runtime`, `original` and `reference` exist only in a reference build |
| `tools` | `resources`: the inspector on the command line; `re`: names, port status, recordings of the original under Wine |
| `.local/` | **ignored**: original data, captures, decompiler output, frame dumps |

Nothing under `runtime/axy-runtime` may name or special-case AirXonix; games differ through options, maps and adapters.

## Editions
All six known builds are the same 1.37 program with small shifts. `src/formats/builds.*` holds one row per build. Reference build for every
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
- The original's registration check is off limits: recognise it, name it, leave it alone. The native game has no registration. No bypass, no key,
  no credentials in code, logs or documents.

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
- The CPU is shared too: start builds, game runs, tests and other heavy commands through `cpu-slot` (in `~/.local/bin`; 18 slots for the
  machine, 6 per project): `cpu-slot -n 4 ninja -C build/x -j4`, `cpu-slot timeout 240 CMD` (time limit inside, so that waiting does not
  count), `cpu-slot flock /run/user/1000/gpu-turn scripts/gpu.sh CMD` (in this order: one GPU run at a time for the whole machine), software rendering `LP_NUM_THREADS=2 cpu-slot -n 2 CMD`.
  Commands of a few seconds need no slot. `cpu-slot --status` shows who holds them.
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
The native game without a window, at full speed; needs no GPU as long as neither `--renderer` nor `--present-fps` is given:

    build/<dir>/src/app/airxonix-native --headless --game-dir <game> --steps N --autopilot M --shot STEP:FILE

`M` is the group of levels, 0 to 4, or `all`. `FILE` ends in `.png` (a picture) or `.frame` (for `airxonix-editor --page graphics --open` and
`axy-frame-view`). The run prints what happened and a hash of the state every 1000 steps; equal command lines give equal hashes.

The original in the same way, in a reference build:

    build/<dir>/src/reference/airxonix-original-probe <game> <save> <last tick> shot:<tick>:<file.ppm|file.frame> key:<tick>:<vk>

Is a change still equal to the original? See `src/reference/README` for more options:

    build/<dir>/src/reference/airxonix-lockstep <game> --menus --steps 20000 --dump <folder>
