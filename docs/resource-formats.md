# Resource formats

AirXonix 1.37. Little-endian; floats are IEEE single. The formats were first described for AxySnake; this document says what was confirmed for the six builds of AirXonix.
A script read every record of all six builds without an error. Contents are not reproduced here. Differences between the builds: `resource-versions.md`.

## Where things are

| What | Where | Format |
|---|---|---|
| Pictures | `program.exe`, resource type `BIN`, name `BMPPACK` | below |
| Index of the sound bank | `BIN` / `WAVEPACK` | below |
| Levels and names of the groups | `BIN` / `SOUNDINF` (the name misleads) | `level-format.md` |
| Sound effects | `music/29.mus` | below |
| Music | `music/00.mus` … `09.mus` | below |
| Dialogs, cursor, launcher pictures | ordinary Windows resources | – |
| Models | made in code at the start | `rendering-analysis.md` |
| Texts | in the program | – |
| Fonts | pictures `font` and `fnt2` | below |
| Options, saved games, scores, settings | written next to the program | `save-compatibility.md` |

No resource is compressed, signed or carries a version number. Particles, light and animation have no data files.

## Picture pack

Records without gaps; a record with size 0 ends the list.

| Offset | Type | Meaning |
|---|---|---|
| 0x00 | u32 | size of the record with this header |
| 0x04 | u32 | tag: four characters as one number, so they appear reversed in the file |
| 0x08 | u32 | width |
| 0x0C | u32 | height |
| 0x10 | u16[width × height] | RGB565, top row first |

- In all builds: size = 16 + 2 × width × height for every record, 16 zero bytes at the end, no tag twice, all widths even. 73 pictures in the English builds, 74 in the translated ones.
- Read at 0x4099C0, looked up at 0x409A40. Upper and lower case are different here (in AxySnake they are not). A tag that is missing is skipped: every level list names `txr8`, which no build contains.
- Where a picture goes is decided by the program: a list of `{tag, page, x, y}`, ended by 0 (`LoadTextureImages`, 0x4055B0). Later entries overwrite earlier ones, nothing is cleared.
- No transparency. Black disappears where a picture is drawn additively.

Lists: 0x4211C0 level, 0x4215F0 main menu, 0x421810 options, 0x421AC0 text pages. The resulting atlas is in `rendering-analysis.md`.

| Group | Pictures |
|---|---|
| surfaces, 64 × 64 | 27, named by numbers, `sk…`, `sky…`, `tst…`, `vol…` |
| buttons, banners and signs, 24 high | main menu `m101` to `m106` (`m105` does not exist), options `m201` to `m206`, `on++`, `off+`, game menu `gm01` to `gm04`, `comp`, `gove`, `tout`, `game`, `paus`, `levl`, signs `inf…` |
| counters | `cnt2`, `hear`, `clck`, `perc`, `scor` |
| small colours and marks | `ball`, `xoni`, `spee`, `mony`, `aaaa`, `rrrr`, `vzrv` (disc), `lvzr` (ring, 64 × 64), `temp` |
| characters | `font` 16 × 6 characters, `fnt2` 16 × 10; 16 × 16 pixels each. Translated builds: `fnt2` 16 × 14 characters of 16 × 18 pixels |
| edition | `xon1` name plate, `milk` or `nreg` |

## Sound index and sound bank

`WAVEPACK` is an array of `{u32 tag, u32 length}`: 50 sounds, then an entry with tag 0xFFFFFFFF and length 512, then 0; 416 bytes. There are no offsets: a sound starts where the one before it ends in `29.mus`.
The reader stops after 64 entries (0x4098A0). Lengths add up to 891 221 samples; the bank has 893 269, so 2 048 at the end are not used.

Samples: unsigned 8 bit, mono, 22 050 Hz, no header, silence 0x80. Numbers and events: `audio-analysis.md`.

## Music

The whole file is one stream of the same kind of samples and repeats without a gap. Lengths from 12.0 s (`00.mus`) to 44.6 s (`08.mus`).

## The native game's own data file

The import writes what the game needs from `program.exe` and `29.mus` into `airxonix.data`, beside the folder `music`: edition, pictures, sound effects, level table,
texts and the shape of the character set. The music stays in its own files. The file contains data of the game and must not be passed on.

It begins with a header of 44 bytes: eight bytes `AXDATA` CR LF, a u32 format version, and the SHA-256 of everything behind the header. A file with another version or a wrong
checksum is not used, but made again (`media-import.md`). The rest is described in code only: `transfer()` in `src/data/game_data.cpp` is reader and writer in
one, `src/data/game_data.h` has the structures, and `src/data/extract.cpp` takes them out of the original's files.

## Reading safely

`src/formats` has read-only readers with bounds checks for the packs, the index and the program file. A record that is too small, too large or has an odd width must be rejected: the original trusts all three.
