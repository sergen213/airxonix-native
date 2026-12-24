# Resources of the six builds

Compared by a script on the user's files. Hashes are the first 12 digits of SHA-256. Formats: `resource-formats.md`.

## Resources in `program.exe`

| Type, name | Greenstreet EN | Milka EN | Milka BS | Milka HR | Milka SR | Milka SL |
|---|---|---|---|---|---|---|
| `BIN/BMPPACK` bytes | 548 000 | 563 872 | 619 184 | 619 184 | 619 184 | 619 184 |
| … hash | `c8c14ab47973` | `a5945fb6ec8a` | `12d43760b272` | `ab149f31956f` | `f7baea2d47c2` | `02d036ff6eb7` |
| … pictures | 73 | 73 | 74 | 74 | 74 | 74 |
| `BIN/WAVEPACK`, 416 bytes | `1d03171bafc0` | same | same | same | same | same |
| `BIN/SOUNDINF`, 7 332 bytes | `9d98883956fd` | same | `26af403cff65` | `cce3ea5a5160` | `2b8b7a72c400` | `64615c99bda5` |
| cursor 1, group `CURSOR` | same everywhere | | | | | |
| bitmap 125, 1 256 bytes | `2f57d4c15cfc` | same | `8cf6e9683bc1` | `6fe1c0c874d8` | as BS | `b985c7d76ead` |
| bitmap 150, 1 256 bytes | – | yes | – | – | – | – |
| bitmaps 151 (31 064 bytes), 152 (17 496 bytes) | – | yes | same | same | same | same |
| bitmap `TITLE`, 210 350 bytes | yes | – | – | – | – | – |
| bitmap `BITMAP`, 20 266 bytes | – | – | yes | same | same | same |
| dialog `DIALOG2` | 244 bytes | 328 bytes | 328 bytes | as BS | as BS | 332 bytes |
| dialogs `ENG_DIALOG`, `WARNING`, `WARNING1` | English | same | translated | translated | translated | translated |

The resource language is Russian (1049) or English (1033) in the English builds and neutral, Croatian (1050) or Slovenian (1060) in the others, so a reader must search by type and name, not by language.

## Levels

`SOUNDINF` differs only in bytes 4 to 60, the names of the five groups. All level records are identical in the six builds: one level data revision.

## Pictures

- Milka English against Greenstreet: `milk` (128 × 64) instead of `nreg` (16 × 16). All other 72 pictures are identical.
- Translated builds against Milka English: 29 pictures differ and `gcom` (128 × 24, "complete" for a whole game) is new. The changed ones are all pictures with words
  (`m1..`, `m2..`, `gm0.`, `on++`, `off+`, `comp`, `gove`, `tout`, `game`, `paus`, `levl`, `infs`, `infa`, `infl`, `inft`), the percent sign `perc`, and `fnt2`, which grew from 256 × 160 to 256 × 256.
- Equal in the four translated builds: `fnt2`, `perc`, `game`. Serbian differs from Bosnian only in `tout` and `inft`; Croatian shares the signs with Bosnian but has its own buttons, `gove` and `levl`.
- Never different: all surfaces, the character set `font`, digits, heart, clock, `inf$`, colour swatches, name plate, brand picture.
- `gcom` is used by a second level list (`milka-sl` 0x421580) that the end of a group loads.

## Loose files

`AirXonix.exe`, ten music tracks and the sound bank are identical in all editions. `eng.gif` is the same in both English editions. Help pages differ. See `installation-audit.md`.

## Identifiers

| Identifier | Values |
|---|---|
| executable | `Build::id` in `src/formats/builds.h`, by SHA-256 of `program.exe` |
| resource revision | follows from the executable: all resources except sound and music are inside it |
| level data revision | one for all |
| sound and music revision | one for all |
| localisation | `Build::language` |
| save format | one for all |
