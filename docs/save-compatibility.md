# Saved games, scores and settings

The native game reads and writes `gameinf.bin` and `hscore.bin` in the original's format, byte for byte, so they can be copied in both directions.
It neither reads nor writes `setup.bin`.
Structures: `GameOptions`, `SaveSlot`, `HighScoreFile`, `SetupFile` in `src/game/profile_records.h`. Addresses: Milka English build.

| File | Size | Image in memory | Content |
|---|---|---|---|
| `gameinf.bin` | 284 | 0x5B1CC0 | options, keys, saved games |
| `hscore.bin` | 1 600 | 0x53F530 | high scores |
| `setup.bin` | 920 | 0x44ADC8 | only the original: start dialog, and a registration block that is copied unchanged and never examined |

All three are plain memory images: little-endian, no version, no checksum, no text end marks. The game has no player profiles, no list
of finished levels and nothing to unlock. A saved game is the only progress. The registry is not used for any of this.

## `gameinf.bin`

| Offset | Type | Content | Default |
|---|---|---|---|
| 0x00 | f32 | game speed 0 … 1 000; factor = 1 + (value − 800) × 0.00025, so 0.80 … 1.05 | 800 |
| 0x04 | f32 | sound volume 0 … 1 000; loudness 0, or value × 0.00075 + 0.25 | 1 000 |
| 0x08 | f32 | music volume, same formula | 800 |
| 0x0C | u32 | line confirmed last in the choice of the group; 5 = "load game" | 0 |
| 0x10 | u32 | group played last; table shown first in the high scores | 0 |
| 0x14 | u32 × 4 | extra virtual keys: forward, backward, left, right | A, Z, X, C |
| 0x24 | u32 | speech on | 1 |
| 0x28 | 24 bytes × 10 | saved games; the menus reach nine | 0 |
| 0x118 | u32 | line confirmed last in the save or load screen; 9 = "return" | 0 |

Key numbers from 0x100 are joystick directions and buttons of the engine.

Saved game: `{u32 used, u32 group, u32 level (from 1), i32 score, i32 lives, i32 restarts left}`.

- Score and lives are those **at the start of the level**. A loaded game always begins the level again.
- Saving overwrites a slot without a question.
- Restarts: 5 per game, one less for every Backspace. Loading *during play* also costs one, loading from the choice of the group does not.
  A slot saved with 0 and loaded during play goes on with −1, and because the program only tests for "not 0", restarts are then unlimited.
  This is original behaviour and is kept.
- Group and level are used without a check. A level above the group's count starts no level; the high scores appear at once.

## `hscore.bin`

Eight tables of 200 bytes, index = group, five in use: ten names of 16 bytes, then ten u32 scores.

- Sorted by score, highest first. A new score goes behind equal ones and pushes the last row out.
- It must be higher than the tenth score, so 0 never enters.
- Name: up to 16 characters, 0x20 – 0x7A and 0xC0 – 0xFF of the Windows code page; other characters become `~`. Spaces and full stops at the
  end are replaced by full stops when the name is confirmed. An unused row is 16 full stops and 0.
- The name must have at least one other character. Escape works only while the field is empty and gives the entry up.
- Games end up here after the last life or after the last level of the group, not when they are left.

## `setup.bin`

| Offset | Type | Content |
|---|---|---|
| 0x000 | u32 | show the warning about software drawing again |
| 0x004 | u32 | sound on |
| 0x008 | u32 | bits 0 – 3: joystick sensitivity 0 – 2; bit 4: use joystick |
| 0x00C | u32 | allow Alt+Tab |
| 0x010 | u32 | identifier of the chosen device |
| 0x014 | u32 | number of devices |
| 0x018 | 24 bytes × 32 | per device: identifier, screen width, mipmaps, wait for vertical blank, high-quality objects, high-quality textures |
| 0x318 | 128 bytes | registration block. Not analysed. Copy it unchanged, never show or log it. |

The original's engine writes it before and after the start dialog. If the number of devices differs from the file, all device settings return to their
defaults. The native game has no start dialog and no use for this file; a copy taken over into a profile is kept as it is.

## When files are written

`LoadFile` (0x4092F0) succeeds when it gets the full number of bytes; longer files are accepted. `SaveFile` (0x409360) writes over the
existing file without shortening it and without a temporary file. The native game (`src/app/profile_directory.cpp`) replaces the file atomically and keeps the
version before as `.bak`.

- Missing or too short files are replaced by defaults **and written at once**. A damaged file is therefore gone after one start of the
  original program; check sizes before starting. The native game does the same, but the `.bak` remains.
- The original believes every value in `gameinf.bin`. Before a session starts, `airxonix-native` sets impossible ones back to their defaults and keeps the
  file as it was as `gameinf.bin.damaged`.
- Changes are written only when the screen has faded out. The table is in `menu-flow.md`, "Leaving without losing data", with the
  consequence for quitting.

## Finding out what a file is

| Finding | Meaning |
|---|---|
| `gameinf.bin` 284, `setup.bin` 920 | AirXonix |
| `gameinf.bin` 368, `setup.bin` 896 | AxySnake. Not to be imported: AirXonix would accept its longer `gameinf.bin` and read it wrongly |
| `hscore.bin` 1 600 | same size and structure in both games; only the neighbouring files tell them apart |
| shorter | damaged |

Values worth checking on import: volumes and speed 0 … 1 000, used slots with group 0 … 4 and a level from 1 to the group's count, lives 1 or
more, scores falling within a table.

## Checked

| Check | Result |
|---|---|
| Defaults written by the original code: 284 and 1 600 bytes, values as above | run |
| Slot written by the save screen: group, level 2, score at the start, 3 lives, 5 restarts, slot number | run |
| Slots built by hand loaded for each of the 82 levels | run |
| Changed speed, volumes, speech and four keys found in the file after leaving the options, not before | run |
| Name found in the file after the screen has faded out, not before | run |
| The files written by the native game against those of the original | compared by `airxonix-lockstep` |
| Files from the original program on Windows loaded natively, and the other way round | UNVERIFIED |
| The other five builds | the code uses the same names and sizes (static); not run |
