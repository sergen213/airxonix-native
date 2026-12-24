# Architecture decisions

Short records: why something is as it is, what else was possible, what it costs. State of 2026-12-24.

## 0. The game is rewritten; the original becomes the reference

- **Context.** On 2026-12-24 the user changed the goal: AirXonix shall be a true native port. Decision 1 gave a playable game quickly, but it
  needs `program.exe`, a 32-bit code segment and emulated Windows interfaces for ever.
- **Decision.** Engine and game are written anew as readable C++ in `src/engine` and `src/game`. The runtime of decision 1 stays the playable
  version and the judge until the last function is replaced. Then only developers build it.
- **Alternatives.** Static recompilation or translated decompiler output: not readable, still the original's program. Rewriting without a
  running original beside it: no proof of exactness.
- **Consequence.** Every function is compared with the original in the same process, over real play, down to random numbers and pixels of
  the Classic picture. `docs/port-status.md` holds the count. Publishing the reconstructed code is the user's decision.

## 1. The original program runs; it is not rewritten

*Replaced by decision 0. It describes the version that is playable until then.*

- **Context.** The game must play exactly like the original. A rewrite has to prove that for every rule; no source code is public.
- **Decision.** `program.exe` is mapped at 0x400000 inside a 64-bit Linux process. The processor runs it through a 32-bit code segment.
  Every Windows and DirectX function it imports is a native C++ function in `runtime/axy-runtime/win32`.
- **Alternatives.** Wine or Proton: works, but gives us neither the scene nor a steady clock. A rewrite from decompiled code: legal and
  exactness risks. Translating the machine code to C: large, and generated from the original.
- **Consequence.** Gameplay is the original's by construction, and the repository contains nothing of the game. Only x86-64 Linux
  works; `modify_ldt` must be allowed; one game per process.

## 2. The shared runtime is a fork

- **Context.** AxySnake and AirXonix use the same engine, but a different version, linked in a different way.
- **Decision.** This repository started as a copy of axysnake-native `5aeaf5a`. `runtime/axy-runtime` names no game; differences go
  through options, address maps and adapters.
- **Alternatives.** A separate runtime repository or a submodule: every change would need two releases while both games still move.
- **Consequence.** Fixes have to be carried over by hand in both directions. Keeping the runtime free of game names keeps a later
  merge possible.

## 3. Simulated clock with a fixed step

- **Context.** The original measures the time of each picture, takes the mean of four and cuts it to whole milliseconds. Its behaviour
  therefore depends on the frame rate.
- **Decision.** The game's main thread sees a clock that advances by the same step for every picture it makes, 8 ms by default. The
  display interpolates between two finished steps.
- **Alternatives.** Real time, as on Windows: different results on every computer, no replays. Patching the game's time code: changes
  the original for no gain.
- **Consequence.** The same input gives the same game at any refresh rate; replays, tests and checkpoints rest on this. The picture is
  about one step late; an option shows the newest step instead. The step is one of many the original could have had, so
  a comparison with Windows must state both.

## 4. Two descriptions of a picture

- **Context.** The original projects and lights everything on the CPU. Direct3D receives only finished triangles.
- **Decision.** A `gfx::Frame` holds those triangles *and* the same draws in world space, taken from the engine's scene calls.
- **Alternatives.** Triangles only: nothing to light, shadow or view from the side. World space only: no exact Classic picture and no reference to
  test against.
- **Consequence.** Classic is drawn from the first, Enhanced from the second. The simulation is finished before either is read, so graphics cannot
  change the game. Every engine function that draws needs a hook.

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
  image, archive or folder; it never writes to it.
- **Alternatives.** Downloading the trial version for the user: not ours to distribute, and a different build (1.45).
- **Consequence.** Tests in public use made-up data; tests with the game are skipped without it. A content gate stops the package when it finds
  game data. Enlarged textures are derived from the game and stay on the user's computer.

## 8. Six builds through one address translation

- **Context.** Six builds are known: the Greenstreet CD and the Milka CD in five languages. All report the same version text, but code and data
  are shifted by small amounts.
- **Decision.** Addresses are written once, for the English Milka build. `src/game/builds.*` recognises a program by its SHA-256
  and translates addresses with a generated table of segments.
- **Alternatives.** An address list per build: six times the work and the errors. Searching for code patterns at start: can find the wrong
  place without anyone noticing.
- **Consequence.** An unknown build is imported but not started. A new one needs a row and a generated table, not new code. At least two
  more builds of this family exist ([external-research.md](external-research.md)).

## 9. Registration is the game's own business

- **Context.** AirXonix was sold as shareware and on CD. The six known 1.37 builds are full versions: none has a screen, dialog field or
  text for a name or code, and all 82 levels, saving and scores are open. A check still runs inside the program (`menu-flow.md`).
- **Decision.** The check is recognised, named and left alone: not analysed, changed, answered or avoided. The application has no
  registration function, because there is nothing it could hand a code to.
- **Alternatives.** Skipping the check or shipping a key: not ours to give, and not needed.
- **Consequence.** If a build with a registration dialog turns up, it needs its own row in `builds.*` and a decision of its own.
  Registration data stays out of the repository, packages, logs, replays and diagnostic reports.
