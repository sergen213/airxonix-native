# Importing the game

You need your own copy of AirXonix. The import copies it once; the original is only read. Wine and Windows are not needed.

The native game does not run anything of it. While importing, pictures, sounds, texts and levels are taken out of `program.exe` and `music/29.mus` into one file,
`airxonix.data`. That file and the music are all the game needs. The other files stay in the imported folder so that the copy is complete, but you may delete them: the game
still plays, the launcher shows the installation as ready and names them as no longer needed, and a repair brings them back.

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
as not supported: its data cannot be taken out, so it gets no `airxonix.data` and cannot be started. An incomplete one is refused.

A known edition with missing or changed files is imported too, and the files are named. Without `music/29.mus` there are no sound effects.

## Damaged media

An image or archive whose end is missing is accepted when every file of the game is whole, with a note. Otherwise nothing is
imported and the message names a file that could not be read. One damaged setup program does not hide the others on the same medium.

## Saved games

Saved games beside an installed copy (`setup.bin`, `gameinf.bin`, `hscore.bin`) never become part of the installation. The import says that they are
there; `--with-saves` copies them into the active profile. An existing profile is backed up first. The game uses `gameinf.bin` and `hscore.bin`;
`setup.bin` belongs to the original's start dialog and is only kept.

## Files that are never touched

Files whose names contain `registration`, `serial` or `crack`, and `*.nfo` files, are never opened, copied, hashed or named in a log. None of the six
editions has a registration.

## On the command line

| Command | Purpose |
|---|---|
| `--import-media FILE` | import any of the kinds above |
| `--import-installer`, `--import-archive`, `--import-iso`, `--import-cue`, `--import-dir` | the same; the content decides, not the option |
| `--edition ID` | which edition; the ending is enough when it is unambiguous: `--edition milka-hr`, `--edition hr` |
| `--with-saves` | see "Saved games" |
| `--list-installations` | imported, registered and detected copies |
| `--validate-assets` | quick check: presence, sizes, and the content of the program. Fails only for what the player would notice |
| `--verify-installation [DIR]` | compares every file with its SHA-256. Fails for every missing or changed file, also for those that are not needed to play |
| `--repair-installation [FILE]` | restores bad files, by default from the media of the import |

`--game-dir` names the destination of an import or the installation to check. `--data-dir` and `--config-dir` replace the XDG directories.

Exit status: 0 done, 1 failed, 2 wrong usage, 3 file or edition not found, 4 unusable media, 5 not enough space, 6 already imported, 7 files are
damaged, 8 intact but not a supported edition, 9 another game, 10 several editions (they are listed; choose with `--edition`), 130 cancelled.

## Where things go

| Place | Content |
|---|---|
| `$XDG_DATA_HOME/airxonix-native/installations/<edition>/` | the files of the original, `airxonix.data` and `manifest.json` |
| `$XDG_DATA_HOME/airxonix-native/installations.json` | other import destinations and folders used in place |
| `$XDG_DATA_HOME/airxonix-native/profiles/<name>/` | saved games and scores; never inside an installation |
| `$XDG_STATE_HOME/airxonix-native/logs/import-*.log` | one log for each import |

## How an import stays safe

1. A directory `airxonix.staging-<random>` is made beside the destination and locked for as long as the import runs.
2. The media is unpacked there. Names that lead outside, links and devices make the import stop.
3. Every file is hashed. `airxonix.data` is made from the unpacked files and hashed as well.
4. Everything is flushed to disk, and the manifest with all files and checksums is written.
5. One rename makes the finished directory visible. An existing directory is never replaced.

Cancelling removes the staging directory. After a crash or `kill -9` the kernel releases the lock, and the next start removes the directory; a
running import is left alone. The same edition is not imported twice into one place, whatever medium it comes from.

Repair takes the installed edition from the medium, compares every needed file with the recorded checksum, and only then replaces the
bad files one by one. A medium without that edition is refused. Other files in the installation stay. `airxonix.data` is judged by its own
checksum and format instead of the record, because the game may have made it again since. A repair replaces it when it cannot be used, or when it
has no sounds and the medium does.

If `airxonix.data` is missing, damaged or of an older version when the game starts, for example in an installation from an older version of this program,
it is made again from the `program.exe` beside it.

A folder used in place is never written to. It gets no `airxonix.data`; its `program.exe` is read at every start instead, and must stay there.

Removing an installation deletes the files listed in its manifest. Files that you added stay. A folder used in place is only taken off the list.

## Tests

`ctest -R '^(installer|media)\.'` runs with synthetic files. With `AXY_MEDIA_DIR=<directories separated by ':'>` the real archives are imported,
cancelled, killed, verified and repaired as well. A real CD drive was not available for testing.
