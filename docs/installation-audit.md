# What an installation of AirXonix 1.37 contains

The Greenstreet edition has 20 files, each Milka edition 16. An import by this program was compared byte for byte with what
`innoextract` delivers for all six editions: identical, plus our `manifest.json`.

## The same in every edition

| File | Bytes | SHA-256 (start) |
|---|---|---|
| `AirXonix.exe` | 36 864 | `7c2ab0abeefd3e2d` |
| `music/00.mus` | 264 705 | `095671cc24f7ab1d` |
| `music/01.mus` | 298 689 | `8e46b88e04afa0c3` |
| `music/02.mus` | 617 403 | `dd2879da5b34b3b6` |
| `music/03.mus` | 916 415 | `2030e01aa3e4a648` |
| `music/04.mus` | 947 777 | `9a30bc7bf85d4268` |
| `music/05.mus` | 973 313 | `fc18fff7750ed651` |
| `music/06.mus` | 684 867 | `c443d2a0c1279943` |
| `music/07.mus` | 908 139 | `fbf3316a3cd3f19e` |
| `music/08.mus` | 983 937 | `2ff0727c57ac7e42` |
| `music/09.mus` | 529 922 | `3efd24240c51852f` |
| `music/29.mus` | 893 269 | `67d1b699cf8a2ebc` |

## Different

| Edition | File | Bytes | SHA-256 (start) |
|---|---|---|---|
| Greenstreet EN | `eng.gif` | 5 691 | `d93d4e2e0bf9dc97` |
| Greenstreet EN | `license.txt` | 2 155 | `6058586c9ad3a6a1` |
| Greenstreet EN | `program.exe` | 1 040 384 | `438afaad4bc584c0` |
| Greenstreet EN | `readme.htm` | 12 352 | `b3b857ca42dedb27` |
| Greenstreet EN | `readme_DA.htm` | 12 645 | `98481f11788e9434` |
| Greenstreet EN | `readme_FI.htm` | 13 844 | `ea5c049ca402c008` |
| Greenstreet EN | `readme_NO.htm` | 12 742 | `1fb14c5568a7da00` |
| Greenstreet EN | `readme_SW.htm` | 15 262 | `641f2e9afc68b183` |
| Milka EN | `eng.gif` | 5 691 | `d93d4e2e0bf9dc97` |
| Milka EN | `hlp.ico` | 1 078 | `fa0d28a4711dd865` |
| Milka EN | `program.exe` | 892 928 | `444d8f32885c6f24` |
| Milka EN | `readme.htm` | 12 233 | `4fff72705d10da34` |
| Milka BS | `eng.gif` | 5 945 | `9ad567a7010f0f48` |
| Milka BS | `hlp.ico` | 1 078 | `fa0d28a4711dd865` |
| Milka BS | `program.exe` | 970 752 | `44a6250aff31c7f7` |
| Milka BS | `readme.htm` | 12 809 | `186d70a708130d7b` |
| Milka HR | `eng.gif` | 5 952 | `d1094e1b93260178` |
| Milka HR | `hlp.ico` | 1 078 | `fa0d28a4711dd865` |
| Milka HR | `program.exe` | 970 752 | `3da19f7e5a38721f` |
| Milka HR | `readme.htm` | 12 266 | `f84f72860155fddd` |
| Milka SR | `eng.gif` | 5 887 | `14335ca1624b915f` |
| Milka SR | `hlp.ico` | 1 078 | `fa0d28a4711dd865` |
| Milka SR | `program.exe` | 970 752 | `14a9edb05b77a0f8` |
| Milka SR | `readme.htm` | 12 809 | `186d70a708130d7b` |
| Milka SL | `eng.gif` | 5 654 | `79b5f1e342082804` |
| Milka SL | `hlp.ico` | 1 078 | `fa0d28a4711dd865` |
| Milka SL | `program.exe` | 970 752 | `c31a4e7b2b06c6b7` |
| Milka SL | `readme.htm` | 12 561 | `23c8b92c32fdef04` |

Sound and starter are the same everywhere. The Bosnian and the Serbian edition share the help page but not the program or the
picture. The Greenstreet edition alone has `license.txt` and four Scandinavian help pages.

## Which files the game needs

| Files | Purpose | Without them |
|---|---|---|
| `program.exe` | game, engine, pictures, levels and sound index in one file | nothing to import; the only required file. After the import the native game plays from `airxonix.data` |
| `music/29.mus` | bank with all sound effects, 8-bit samples without a header | with sound on, the original program crashes at its first sound (0x40a317, Milka English; seen in the reference, not tried on Windows). The native game has no sound effects then |
| `music/00.mus` … `09.mus` | music, stored the same way | the game runs without music |
| `AirXonix.exe` | small starter for `program.exe` | not used by the native program |
| `readme*.htm`, `eng.gif`, `hlp.ico`, `license.txt` | help and licence | not used by the native program |

This was tried with the original, Milka English, in what is now `airxonix-original-probe`: menu and first level, 6000 steps, once with only `program.exe` and `music/29.mus`, once with only
`program.exe` and the sound off. Everything is imported all the same, so that the copy is complete.

## `program.exe`

| | Greenstreet EN | Milka EN | Milka BS, HR, SR, SL |
|---|---|---|---|
| Linked | 26 Sep 2001 | 9 Dec 2002 | 17 Dec 2002 |
| Code section | 0x3604E | 0x3603E | 0x363FE (SL) |
| Resources | 0xBC338 | 0x98EC0 | 0xAB170 (SL) |

- 32-bit Windows GUI program for x86, fixed base 0x400000, four sections, no relocation section. No version resource, so only the
  digest tells editions apart.
- Imports WINMM, DDRAW, DSOUND, KERNEL32, USER32, GDI32, ADVAPI32 and SHELL32. Neither Direct3D nor DirectInput is imported by name.
- Three resources of the type `BIN` hold the game data (0.53 to 0.60 MiB); the rest are a cursor, bitmaps and dialogs.
- Registry: the engine reads the Windows version, the DirectX version and the processor name for its log. The functions listed for this
  only read. The setup programs' own registry entries were not examined.

## Files the game adds later

`setup.bin`, `gameinf.bin` and `hscore.bin` appear beside the program on Windows, and `initlog.txt` when the engine writes its log. They belong to
the player: an import leaves them out of the installation and offers the saved games for a profile.

## What the original installer also does

It creates shortcuts (`group/`) and an uninstaller. The importer does neither, and leaves uninstaller files of an installed copy behind.
