# airxonix-native

**AirXonix 1.37** (AxySoft, 2001-2002) as a native game for 64-bit Linux, without Wine or Proton, with an optional
enhanced picture up to ray tracing. An unofficial, non-commercial project; not affiliated with AxySoft.

**The game is rewritten completely, and it plays like the original:** every function of the game and its engine was compared
with the original during real play, down to the last bit ([docs/port-status.md](docs/port-status.md)).

**You need your own copy of the original**, because this repository contains no part of it: the CD, a disc image, an installer, an
archive of one, or an installed copy. The import takes pictures, sounds, texts and levels out of its `program.exe` once. After
that the file is not needed to play; it stays in the imported folder for checks and repair. The music stays in its own files.

## What it does

- The same rules, levels, timing and sound as the original, down to its random numbers. The few deliberate differences are
  [listed](docs/port-status.md#differences-on-purpose).
- Shows the original picture (**Classic**) or an enhanced one: high resolution, real wide screen, solid field with soft shadows,
  round balls, light from trail, bonuses and lamps, reflections, optional ray tracing.
- Pictures are independent of the simulation: any refresh rate, same game, same speed.
- Imports the game with a graphical assistant, checks and repairs it. Six editions are known: English (Greenstreet CD, Milka CD),
  Bosnian, Croatian, Serbian and Slovenian (Milka CD). Several can be installed side by side.
- Keys and controller buttons for everything, profiles with backups, replays, ghosts, practice mode with checkpoints, custom levels.
- An editor with inspectors for resources, original levels, the running simulation, the picture and replays.

## Start

1. Download `AirXonix-Native-…-x86_64.AppImage` from the [releases](https://github.com/sergen213/airxonix-native/releases), make it
   executable (`chmod +x`) and start it. The `tar.xz` holds the same game and the editor in one folder, to unpack anywhere. Both need glibc 2.39 or
   newer (Ubuntu 24.04 and later).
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

Linux on a 64-bit x86 processor, the only kind it is built and tested on; Vulkan 1.3 or OpenGL 4.5; Wayland or X11. Ray tracing
needs a device with ray queries or ray tracing pipelines.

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
| The native game against the original | [state of the port](docs/port-status.md), [tests](docs/testing.md), [names of all functions and variables](docs/symbols.md) |

Licence: GPL-3.0-or-later for this project's code. AirXonix is the property of its authors.
