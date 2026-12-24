# Importing the game

You need your own copy of AirXonix. The import copies it once; the original is only read. Wine and Windows are not needed.

## What can be imported

| Kind | Formats |
|---|---|
| Setup program | the original Inno Setup installer |
| Archive | ZIP, 7z, RAR, CAB, tar. Setup programs, disc images and installed copies inside are found, up to three levels deep |
| Disc image | ISO 9660 (`.iso`, `.img`); raw copies (`.bin`, `.img`, `.mdf`) with 2352, 2368 or 2448 bytes per sector, also through their `.cue` or `.mds` sheet |
| CD drive | the device, for example `/dev/sr0`, or the folder where the disc is mounted |
| Folder | an installed copy from Windows or Wine, a copied disc, an earlier import |

Images are read directly; nothing is mounted and no administrator rights are needed. Multi-part and password-protected archives must be
unpacked first. On a disc with several data sessions only the first is read.

## Editions

A medium can hold several editions; the Milka CD has five languages. You choose one, and can import the others as well: each gets its own
directory. The file `program.exe` decides which edition a copy is.

| Edition | Name |
|---|---|
| `airxonix-1.37-greenstreet-en` | English, Greenstreet CD |
| `airxonix-1.37-milka-en` | English, Milka CD |
| `airxonix-1.37-milka-bs`, `-hr`, `-sr`, `-sl` | Bosnian, Croatian, Serbian, Slovenian, Milka CD |

Any other complete `program.exe` is imported as an unknown edition, `unknown-<start of its SHA-256>`. It is kept apart from all others and marked
as not supported. An incomplete one is refused.

A known edition with missing or changed files is imported too, and the files are named.

## Damaged media

An image or archive whose end is missing is accepted when every file of the game is whole, with a note. Otherwise nothing is
imported and the message names a file that could not be read. One damaged setup program does not hide the others on the same medium.

## Saved games

Saved games beside an installed copy (`setup.bin`, `gameinf.bin`, `hscore.bin`) never become part of the installation. The import says that they are
there; `--with-saves` copies them into the active profile. An existing profile is backed up first.

## Registration text

If a text file with `registration` in its name lies beside the medium or inside the archive and has exactly one `Name:` and one `Code:` line, it can be
handed to the game's own registration dialog. This happens only when you ask for it (`--use-registration-note`). The text is read into memory,
passed through standard input, and never copied, stored by the importer, logged or put on a command line. Two different texts count as none.

Other files whose names contain `registration`, `serial` or `crack`, and `*.nfo` files, are skipped.

## On the command line

| Command | Purpose |
|---|---|
| `--import-media FILE` | import any of the kinds above |
| `--import-installer`, `--import-archive`, `--import-iso`, `--import-cue`, `--import-dir` | the same; the content decides, not the option |
| `--edition ID` | which edition; the ending is enough when it is unambiguous: `--edition milka-hr`, `--edition hr` |
| `--with-saves`, `--use-registration-note` | see above |
| `--list-installations` | imported, registered and detected copies |
| `--validate-assets` | quick check: presence, sizes, and the content of the program |
| `--verify-installation [DIR]` | compares every file with its SHA-256 |
| `--repair-installation [FILE]` | restores bad files, by default from the media of the import |

`--game-dir` names the destination of an import or the installation to check. `--data-dir` and `--config-dir` replace the XDG directories.

Exit status: 0 done, 1 failed, 2 wrong usage, 3 file or edition not found, 4 unusable media, 5 not enough space, 6 already imported, 7 files are
damaged, 8 intact but not a supported edition, 9 another game, 10 several editions (they are listed; choose with `--edition`), 130 cancelled.

## Where things go

| Place | Content |
|---|---|
| `$XDG_DATA_HOME/airxonix-native/installations/<edition>/` | the game and `manifest.json` |
| `$XDG_DATA_HOME/airxonix-native/installations.json` | other import destinations and folders used in place |
| `$XDG_DATA_HOME/airxonix-native/profiles/<name>/` | saved games and scores; never inside an installation |
| `$XDG_STATE_HOME/airxonix-native/logs/import-*.log` | one log for each import |

## How an import stays safe

1. A directory `airxonix.staging-<random>` is made beside the destination and locked for as long as the import runs.
2. The media is unpacked there. Names that lead outside, links and devices make the import stop.
3. Every file is hashed and flushed to disk, and the manifest is written.
4. One rename makes the finished directory visible. An existing directory is never replaced.

Cancelling removes the staging directory. After a crash or `kill -9` the kernel releases the lock, and the next start removes the directory; a
running import is left alone. The same edition is not imported twice into one place, whatever medium it comes from.

Repair takes the installed edition from the medium, compares every needed file with the recorded checksum, and only then replaces the
bad files one by one. A medium without that edition is refused. Other files in the installation stay.

Removing an installation deletes the files listed in its manifest. Files that you added stay. A folder used in place is only taken off the list.

## Tests

`ctest -R '^(installer|media)\.'` runs with synthetic files. With `AXY_MEDIA_DIR=<directories separated by ':'>` the real archives are imported,
cancelled, killed, verified and repaired as well. A real CD drive was not available for testing.
