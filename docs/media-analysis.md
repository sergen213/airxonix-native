# Media supplied for this project

Only names, sizes and checksums are recorded here; all files stay outside Git. SHA-256 values are shortened to 16 digits. The
complete values of the installed files are in `src/launcher/media.cpp`.

## Archives

| Archive | Bytes | SHA-256 | Way to the game |
|---|---|---|---|
| `AirXonix_Win_EN_ISO_v137.zip` | 17 269 601 | `f7db2f187b58dcd3` | ZIP → `AIRXONIX.ISO` → `Setup.exe` |
| `AirXonix_Win_EN-SR-HR-SL-BS_Milka_CD_v137_Full.zip` | 60 457 140 | `680960638fffb141` | ZIP → `AirXonix/AirXonix/Setup_*.exe`, one for each language |

Both contain version 1.37. No medium of 1.36 or 1.45 was available.

## Setup programs

All six are Inno Setup programs with data version 2.0.18 and the title "AirXonix version 1.37". `innoextract` 1.9 unpacks them.

| Setup program | Language it names | Bytes | SHA-256 | Edition | `program.exe` |
|---|---|---|---|---|---|
| `Setup.exe` (Greenstreet CD) | English | 5 793 071 | `87fbb459eeaebd25` | `airxonix-1.37-greenstreet-en` | `438afaad4bc584c0` |
| `Setup_ENG.exe` (Milka CD) | English | 5 656 187 | `390cf7282acd5c2a` | `airxonix-1.37-milka-en` | `444d8f32885c6f24` |
| `Setup_BOS.exe` (Milka CD) | Serbian | 5 675 089 | `2e4c5a47c7771701` | `airxonix-1.37-milka-bs` | `44a6250aff31c7f7` |
| `Setup_KRO.exe` (Milka CD) | Hrvatski | 5 674 166 | `1d5541f7e04b7392` | `airxonix-1.37-milka-hr` | `3da19f7e5a38721f` |
| `Setup_SER.exe` (Milka CD) | Serbian | 5 674 860 | `9162e41d1bf617b2` | `airxonix-1.37-milka-sr` | `14a9edb05b77a0f8` |
| `Setup_SLO.exe` (Milka CD) | Slovenski | 5 672 390 | `4eb19986a0e5af66` | `airxonix-1.37-milka-sl` | `c31a4e7b2b06c6b7` |

The setup program for Bosnian names its language "Serbian". An edition is therefore recognised by `program.exe`, never by the language
that the setup program states or by its file name.

## The Greenstreet disc image

- ISO 9660, volume name `AIRXONIX`, files dated up to October 2002.
- The volume descriptor states 18 012 160 bytes, the file has 18 010 112: exactly one sector of 2048 bytes is missing at the end. 7-Zip
  reports "Unexpected end of archive". All files can be read, and `Setup.exe` passes its own checksums. The importer accepts the
  image and says what it found.
- Besides the setup program it holds an autostart program, a DirectX 8.0 installer, and per-country web pages and texts
  (`Info/`). None of it is needed. `serialno.txt` is never opened, copied or named in a log.

## The Milka disc

A copy of the CD's files rather than an image: an autostart program with picture and sound, and three DirectX installers (8.0a, 8.1b
twice). None of it is needed.

## Needed from elsewhere

Nothing. The native game does not use DirectX, and pictures, sounds, music and levels are all in the installed files.
