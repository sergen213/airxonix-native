# Resource inspector

`airxonix-resources` lists and checks the files of an AirXonix installation. It only reads them. The *Resources* page of `airxonix-editor` shows the same data with previews.

```
airxonix-resources <command> [--json] [--saves DIR] <game directory>
```

| Command | Result |
|---|---|
| `inspect` | every resource: id, file, offset, size, details, what it uses and what uses it. `--type TYPE` and `--find TEXT` narrow the list |
| `validate` | missing, cut off, misplaced or unknown files, damaged entries, levels that cannot work |
| `statistics` | number and size per type; for every file, how many bytes its format explains |
| `list-types` | the kinds of resources (no directory needed) |
| `verify-references` | whether everything the game refers to exists |

Exit status: 0 no errors, 1 errors found, 2 wrong usage. Notes and warnings do not change the status.

## What is read

| File | Contents |
|---|---|
| `program.exe`, resource `BIN/BMPPACK` | pictures: record size, name, width, height, then RGB565 pixels; a zero size ends the list |
| `program.exe`, resource `BIN/WAVEPACK` | names and lengths of the sounds; a zero name ends the list |
| `program.exe`, resource `BIN/SOUNDINF` | the level table, in spite of its name; see `level-format.md` |
| `program.exe`, code and tables | which screen loads which pictures, the numbers of the sounds, the twelve sets of level pictures and eight menu backgrounds |
| `music/29.mus` | the samples of all sounds, one after the other: unsigned 8 bit, mono, 22050 Hz |
| `music/00.mus` … `09.mus` | music in the same sample format, without a header |
| `AirXonix.exe` | starts `program.exe`; icons only |
| `gameinf.bin`, `hscore.bin`, `setup.bin` | options and saved games, high scores, choices of the start dialog. The last 128 bytes of `setup.bin` are private: they are erased from memory on reading and never shown or copied |

File names are found whatever their case. All other files are listed by name and size and not opened.

Ids are the same in every edition: `texture/ball`, `sound/tick`, `music/03`, `level/2/15` (mode and number), `scene/environment-4`. The names of the modes are shown in the language of the edition.

## Findings

| Code | Meaning |
|---|---|
| `missing-file` | a file the game needs is not there; says so when it lies in the main directory instead of `music` |
| `missing-resource` | `program.exe` lacks one of its lists |
| `truncated`, `unreadable`, `executable` | a file or list ends too early, cannot be read, or is no 32-bit program |
| `missing-reference` | a level, scene or table names something that is not in the files |
| `extra-data` | bytes that no list entry covers |
| `edition` | none of the six known builds of version 1.37: relations are not shown |
| `spelling` | a file name differs in case; harmless |
| `unused`, `duplicate`, `full`, `size` | nothing refers to a resource; a name appears twice; a list is at the engine's limit of 128; a picture is larger than a texture page |
| `levels`, `level`, `save`, `picture` | a level table, level, save file or picture with impossible values |

A complete copy of any of the six editions gives no errors and no warnings. The notes are oddities of the original release: every level asks for a picture `txr8` that no edition has,
1536 bytes at the end of `29.mus` belong to no sound, a few bytes follow the end mark of the picture list, and the translated editions still carry the character set `font` of the English one.
