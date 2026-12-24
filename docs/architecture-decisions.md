# Architecture decisions

Short records: why something is as it is, what else was possible, what it costs. State of 2026-12-24.

## 0. The game is rewritten; the original becomes the reference

*Done: all functions are written and proven, and the application plays the native game only.*

- **Context.** On 2026-12-24 the user changed the goal: AirXonix shall be a true native port. Decision 1 gave a playable game quickly, but it
  would have needed `program.exe`, a 32-bit code segment and emulated Windows interfaces for ever.
- **Decision.** Engine and game are written anew as readable C++ in `src/engine` and `src/game`. The user's data are taken out of `program.exe` once, at
  the import (`src/data`). The runtime of decision 1 is now only the judge: `src/reference`, built with `AXY_BUILD_REFERENCE=ON`, never shipped.
- **Alternatives.** Static recompilation or translated decompiler output: not readable, still the original's program. Rewriting without a
  running original beside it: no proof of exactness.
- **Consequence.** Every function was compared with the original in the same process, over real play, down to random numbers and the exact
  triangles of the Classic picture. Every later change has to pass the same comparison. `docs/port-status.md` holds the count and the differences
  on purpose. Publishing the reconstructed code is the user's decision.

## 1. The original program runs; it is not rewritten

*Replaced by decision 0. It now describes the development-only reference, not the game that players get.*

- **Context.** The game must play exactly like the original. A rewrite has to prove that for every rule; no source code is public.
- **Decision.** `program.exe` is mapped at 0x400000 inside a 64-bit Linux process. The processor runs it through a 32-bit code segment.
  Every Windows and DirectX function it imports is a native C++ function in `runtime/axy-runtime/win32`.
- **Alternatives.** Wine or Proton: works, but gives us neither the scene nor a steady clock. A rewrite from decompiled code: legal and
  exactness risks. Translating the machine code to C: large, and generated from the original.
- **Consequence.** What it plays is the original by construction, and the repository contains nothing of the game. The reference only
  works on x86-64 Linux where `modify_ldt` is allowed, with one game per process. None of this applies to the native game.

## 2. The shared runtime is a fork

- **Context.** AxySnake and AirXonix use the same engine, but a different version, linked in a different way.
- **Decision.** This repository started as a copy of axysnake-native `5aeaf5a`. `runtime/axy-runtime` names no game; differences go
  through options, address maps and adapters.
- **Alternatives.** A separate runtime repository or a submodule: every change would need two releases while both games still move.
- **Consequence.** Fixes have to be carried over by hand in both directions. Keeping the runtime free of game names keeps a later
  merge possible. Since decision 0 the game uses only its general parts (`core`, `gfx`, `renderer`, `audio`, `installer`); `guest`, `win32` and
  `proton` belong to the reference.

## 3. Simulated clock with a fixed step

- **Context.** The original measures the time of each picture, takes the mean of four and cuts it to whole milliseconds. Its behaviour
  therefore depends on the frame rate.
- **Decision.** The native game has no clock of its own: `Game::step` is told how long the last picture was shown, and `Session` always says the same,
  8 ms by default. The game's arithmetic with that number is the original's. The display interpolates between two finished steps.
- **Alternatives.** Real time, as on Windows: different results on every computer, no replays. Another formula for the time: no longer comparable
  with the original.
- **Consequence.** The same input gives the same game at any refresh rate; replays, tests and checkpoints rest on this. The picture is
  about one step late; an option shows the newest step instead. The step is one of many the original could have had, so
  a comparison with Windows must state both.

## 4. Two descriptions of a picture

- **Context.** The original projects and lights everything on the CPU. Direct3D receives only finished triangles.
- **Decision.** A `gfx::Frame` holds those triangles *and* the same draws in world space. The native `Canvas` (`src/engine/canvas.h`) writes both while it
  draws; in the reference they are recorded from the original's calls.
- **Alternatives.** Triangles only: nothing to light, shadow or view from the side. World space only: no exact Classic picture and no reference to
  test against.
- **Consequence.** Classic is drawn from the first, Enhanced from the second. The simulation is finished before either is read, so graphics cannot
  change the game. Every drawing function has to fill in both.

## 5. One renderer contract, two backends

- **Context.** Ray tracing and HDR need Vulkan; some computers have only a good OpenGL driver.
- **Decision.** `renderer.h` describes scenes and options. One frame renderer drives a small device interface with a Vulkan and an
  OpenGL implementation. A software rasteriser in `gfx/` serves as reference for Classic.
- **Alternatives.** Vulkan only: less code, but no fallback. A ready engine: far larger than this game.
- **Consequence.** Every effect except ray tracing has to work in both. The renderer does not know which game it draws.

## 6. The launcher is a separate Qt 6 program

- **Context.** Import, settings, profiles and diagnostics need forms, file dialogs, translations and accessibility.
- **Decision.** Qt Widgets in its own program. It starts the game as a child process; both share the settings file.
- **Alternatives.** Drawing it in the game's window: no accessibility, no native file dialogs. A web view: large.
- **Consequence.** Qt is part of the AppImage, with its licence duties. The game itself needs no Qt, and a crash of one does not end the other.

## 7. Only data the user supplies

- **Context.** AirXonix belongs to AxySoft.
- **Decision.** Repository and packages contain no program, picture, sound, text or level of the game. The import reads the user's disc,
  image, archive or folder; it never writes to it. What the native game needs from `program.exe` goes into `airxonix.data` in the
  imported folder, on the user's computer only.
- **Alternatives.** Downloading the trial version for the user: not ours to distribute, and a different build (1.45).
- **Consequence.** Tests in public use made-up data; tests with the game are skipped without it. A content gate stops the package when it finds
  game data. Enlarged textures are derived from the game and stay on the user's computer.

## 8. Six builds through one address translation

- **Context.** Six builds are known: the Greenstreet CD and the Milka CD in five languages. All report the same version text, but code and data
  are shifted by small amounts.
- **Decision.** Addresses are written once, for the English Milka build. `src/formats/builds.*` recognises a program by its SHA-256
  and translates addresses with a generated table of segments. The game itself knows no addresses: they serve the reference and the
  inspectors, and the import has its own table of the places of each edition's texts (`src/data/text_places.*`).
- **Alternatives.** An address list per build: six times the work and the errors. Searching for code patterns at start: can find the wrong
  place without anyone noticing.
- **Consequence.** An unknown build is imported but not started. A new one needs a row, a generated table and the places of its texts, not new
  code. At least two more builds of this family exist ([external-research.md](external-research.md)).

## 9. No registration

- **Context.** AirXonix was sold as shareware and on CD. The six known 1.37 builds are full versions: none has a screen, dialog field or
  text for a name or code, and all 82 levels, saving and scores are open. The original still contains a check (`menu-flow.md`).
- **Decision.** The native game has no registration, and the import reads none of its data. The original's check is recognised, named and left alone:
  not analysed, changed or answered. In the reference it runs unmodified.
- **Alternatives.** Rebuilding the check: it would need an analysis, and the known editions never show it. Shipping a key: not ours to give, and
  not needed.
- **Consequence.** If a build with a registration dialog turns up, it needs its own row in `builds.*` and a decision of its own.
  Registration data stays out of the repository, packages, logs, replays and diagnostic reports.
