# airxonix-native

Plays your own copy of **AirXonix 1.37** (AxySoft, 2001-2002) natively on 64-bit Linux, without Wine or Proton, with an optional
enhanced picture up to ray tracing. An unofficial, non-commercial project; not affiliated with AxySoft.

**State of the native port.** The game is being rewritten as native source code, function by function. This version still runs the
original program from your copy; [docs/port-status.md](docs/port-status.md) counts what is rewritten and proven equal. When the last
function is done, the program from your copy will only be read once, at import, for its pictures, sounds, texts and levels.

**This repository contains no part of the game.** You need the original CD, a disc image, an installer, an archive of one, or an
installed copy.

## What it does

- Runs the original program itself, directly on the processor. All Windows functions it needs are native Linux code
  (`runtime/axy-runtime`). Rules, levels, timing and sound are therefore the original's, not an imitation.
- Shows the original picture (**Classic**) or an enhanced one: high resolution, real wide screen, solid field with soft shadows,
  round balls, light from trail, bonuses and lamps, reflections, optional ray tracing.
- Pictures are independent of the simulation: any refresh rate, same game, same speed.
- Imports the game with a graphical assistant, checks and repairs it. Six editions are known: English (Greenstreet CD, Milka CD),
  Bosnian, Croatian, Serbian and Slovenian (Milka CD). Several can be installed side by side.
- Keys and controller buttons for everything, profiles with backups, replays, ghosts, practice mode with checkpoints, custom levels.
- An editor with inspectors for resources, original levels, the running simulation, the picture and replays.

## Start

1. Build it, or build the AppImage ([docs/packaging.md](docs/packaging.md)), and start it.
2. Choose **Import** and pick your disc image, installer, archive or folder.
3. Play.

From a terminal:

```sh
airxonix-native --import-media ~/Downloads/AirXonix.zip
airxonix-native --skip-launcher --preset enhanced-high
airxonix-native --help
```

| Key, unless changed | |
|---|---|
| Arrow keys | steer; also in the menus |
| Enter, Esc, P | choose, game menu, pause |
| Backspace | restart the level |
| F2, F3 | save and load the game |
| F6 | switch between Classic and Enhanced while playing |
| F10, F11, F12 | developer overlay, full screen, screenshot |
| F5, F9 | checkpoint save and load, practice mode only |

## Requirements

64-bit x86 processor; Vulkan 1.3 or OpenGL 4.5; Wayland or X11. Ray tracing needs a device with ray queries or ray tracing pipelines.
The memory below 4 GiB must be usable (`vm.mmap_min_addr` at most 65536, the default everywhere).

## Build

```sh
scripts/install-deps.sh
cmake --preset linux-release && cmake --build --preset linux-release
```

Details: [docs/building.md](docs/building.md), tests: [docs/testing.md](docs/testing.md).

## Documents

| | |
|---|---|
| State and gaps | [COMPATIBILITY](COMPATIBILITY.md), [KNOWN_ISSUES](KNOWN_ISSUES.md), [TEST_RESULTS](TEST_RESULTS.md), [PERFORMANCE](PERFORMANCE.md), [ROADMAP](ROADMAP.md) |
| How it works | [decisions](docs/architecture-decisions.md), [timing](docs/timing-analysis.md), [renderer](docs/renderer.md), [replays](docs/replay-system.md) |
| The original game | [gameplay](docs/gameplay-analysis.md), [territory capture](docs/territory-capture.md), [collisions](docs/collision-analysis.md), [menus](docs/menu-flow.md), [levels](docs/level-format.md), [resources](docs/resource-formats.md), [engine](docs/engine-analysis.md) |
| Names of all functions and variables | [symbols](docs/symbols.md) |

Licence: GPL-3.0-or-later for this project's code. AirXonix is the property of its authors.
