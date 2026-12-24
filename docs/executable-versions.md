# Executables

Six builds of `program.exe` are known, all AirXonix 1.37. `src/formats/builds.*` has one row for each and translates addresses between them; `src/data/text_places.*` knows where each keeps its texts.

| Build | Folder of the edition | Linked (UTC) | Bytes | SHA-256 (start) |
|---|---|---|---|---|
| `greenstreet-en` | Greenstreet CD | 2001-09-26 14:19 | 1 040 384 | `438afaad4bc584c0` |
| `milka-en`, **reference** | Milka CD, ENG | 2002-12-09 12:09 | 892 928 | `444d8f32885c6f24` |
| `milka-sl` | Milka CD, SLO | 2002-12-17 16:07 | 970 752 | `c31a4e7b2b06c6b7` |
| `milka-sr` | Milka CD, SER | 2002-12-17 16:33 | 970 752 | `14a9edb05b77a0f8` |
| `milka-bs` | Milka CD, BOS | 2002-12-17 16:35 | 970 752 | `44a6250aff31c7f7` |
| `milka-hr` | Milka CD, KRO | 2002-12-17 19:54 | 970 752 | `3da19f7e5a38721f` |

Common to all: 32-bit x86, base 0x400000, no relocation table, sections `.text`, `.rdata`, `.data`, `.rsrc` at the same places, the same 130 imports, Microsoft linker 6.0, no version resource.
`AirXonix.exe` (36 864 bytes, `7c2ab0abeefd3e2d`) is the same file everywhere and only starts `program.exe`.

## Differences in the code

Every function was compared after masking addresses and branch distances (802 functions of the reference build, library code included).

**Greenstreet against Milka English.** Four functions differ, all because of the brand picture: the menu title (0x411370, 12 bytes longer), the model of the picture (0x4203D0) and the two texture lists that name it (0x4215F0, 0x421810).
All variables have the same addresses. Code behind 0x411E46 lies 16 bytes further on.

**Translated Milka builds against Milka English.**

| Part | Difference |
|---|---|
| texture creation and reload (0x405340, 0x405430, 0x405560) | five pages instead of four |
| text output (0x40B9F0, 0x40BA80, 0x40BB30) | one character set of 16 × 14 characters on page 4 for all screens; the second set-up function 0x40BA80 is gone |
| text screens (0x40E840 to 0x410DF0) | other texts, lengths and columns; `SetTexture(4)` before the text |
| end of a group (0x4195D0) | loads a second level atlas with another word for "complete" (one extra function behind 0x4211C0) |
| texture lists (0x4215F0, 0x421810, 0x421AC0) | character set on page 4 |
| banner models (0x420170), only Bosnian and Serbian | other size or place of a sign |

Rules, movement, enemies, scoring, camera, field drawing, sound and file formats are the same code in all six builds.
Variables do move: nothing before 0x4382B0, up to 0x28 bytes in the constants, 0x10 to 0xA8 in the engine's data and 0x460 to 0x510 in the game's data.

## Address map

`translate(build, address)` turns an address of the reference build into one of another build, `translate_back` does the opposite. Both cover functions, instructions, return addresses and variables, and return 0 for a place without a counterpart.
The tables are segments with a constant distance: 6 for Greenstreet, 110 to 141 for the others.

Made with `tools/re/build_address_map.py` from the user's own files and a list of function starts of the reference build:

    build_address_map.py --starts <list> --source src/formats/builds.cpp --write src/formats/builds.cpp --check

How it works: functions are paired in link order by their masked code, instructions are aligned inside each pair, and variables follow from the operands of aligned instructions. Pairs contradicted by other uses are dropped.
`--check` reads the finished tables and compares them with the files:

| Build | Function starts, unknown | Equal instructions | Equal address operands | `RenderEnd` calls | Drawing calls | Wrong |
|---|---|---|---|---|---|---|
| `milka-en` | 802, 0 | 65 189 | 13 838 | 18 | 181 | 0 |
| `greenstreet-en` | 802, 8 | 65 128 | 13 539 | 18 | 181 | 0 |
| `milka-bs` | 802, 18 | 64 656 | 13 468 | 18 | 181 | 0 |
| `milka-hr` | 802, 18 | 64 699 | 13 480 | 18 | 181 | 0 |
| `milka-sr` | 802, 18 | 64 656 | 13 468 | 18 | 181 | 0 |
| `milka-sl` | 802, 18 | 64 743 | 13 480 | 18 | 181 | 0 |

The unknown starts are small functions of the C and Direct3DX libraries, plus 0x40BA80, which does not exist in the translated builds.

Limits: the end of a variable that is only used through its first address is inferred from where the next known variable begins. Return addresses take precedence where code was inserted directly behind a call, so the first changed
instruction there is not reachable. Some instructions inside a segment differ in a number (text columns, picture coordinates): the place is right, the content is not the same.

All six builds were run without a window in the reference runtime from the menu to the end of a game. Return addresses translated back in all five others matched the draw catalogue without exception.

Other versions (1.36, 1.45) were not available. An unknown `program.exe` is refused.
