# Profiles

## The original

AirXonix has no player profiles. It keeps one set of files beside its program, in the current directory, and every player of the computer
shares it:

| Specification asks for | In AirXonix 1.37 |
|---|---|
| player profiles, profile names | none; a name exists only as text in a line of the high scores |
| saved games | nine slots in `gameinf.bin` |
| level progression, completed modes, unlocked content | nothing is recorded and nothing is locked: every group can be started at any time, always at level 1 |
| high scores | `hscore.bin`, ten lines per group |
| difficulty settings | the game speed in the options, and the choice of the group |
| settings in the registry | none for the player; the engine only reads the versions of Windows and DirectX for its log |
| sound preferences | sound and music volume and speech in `gameinf.bin`, sound on or off in `setup.bin` |
| graphics preferences | `setup.bin`, start dialog |

Formats and the moments at which the files are written are in `save-compatibility.md`.

## The native program

A profile is a directory with `gameinf.bin` and `hscore.bin` in the original's format. The game reads and writes these two and does not know about profiles.

| Path below `$XDG_DATA_HOME/airxonix-native/` | Content |
|---|---|
| `profiles/<name>/` | `gameinf.bin` and `hscore.bin`, each with its version before as `.bak` |
| `profiles/<name>-practice/` | the same for practice sessions, so they never touch progress or scores |
| `profile-backups/<name>-<UTC time>[-reason].zip` | backups; practice files are below `practice/` |

A name has at most 60 bytes, must not start with a dot, dash or space, not end with a space or with `-practice`, and must be usable as a file
name on Windows too.

A profile can also hold a `setup.bin`, taken over from the original or written by a development version that still ran it, and from the latter a
`registry.ini`. The game no longer reads either. What they decided is fixed (high quality) or belongs to this program's own settings.

## Taking over original files

- The launcher looks beside every known copy of the game, and for copies below `Program Files` also in
  `Users/<user>/AppData/Local/VirtualStore/…`, where Windows Vista and later redirect what old programs write. The originals are only read.
- Files are judged by their size before anything is copied. A file that is too short, or that AxySnake wrote under the same name, is left out,
  because the game would replace it with defaults or misread it.
- `hscore.bin` of AxySnake has the same size and cannot be recognised by itself. The `gameinf.bin` beside it tells.
- All six editions use the same three file names, and their code reads and writes the same three sizes. A profile therefore does not belong to
  one edition. The groups have the same numbers, level counts and levels everywhere; only their names are translated.
- Names in the high scores are bytes of the Windows code page of their time. The launcher shows them as Windows-1250, which fits the English and
  the four Balkan editions; names typed on a system with another code page can look wrong there but are kept byte for byte.

## Rules for the application

| Rule | Reason |
|---|---|
| One running game per profile | the program reads the files once at the start and writes them whole; two programs would undo each other's changes |
| Let the game leave its screen before stopping it | see "Leaving without losing data" in `menu-flow.md` |
| Practice, custom levels and checkpoints use the practice directory | a changed level or a restored checkpoint would otherwise produce a normal high score |
| Do not add data to the original's files | they are complete images without a version; own data goes into separate files |
| Treat `setup.bin` and backups as private | a `setup.bin` of the original contains the registration block |

A custom level takes the place of the first level of a group and leaves no trace in a saved game: the slot stores only group and level. Loaded in a
normal session it continues in the original level of that number.

Files in a profile stay the same through repairs, new imports, and changes of graphics or controller settings, because they are outside the
installation.

## Status

| Check | Result |
|---|---|
| Same file sizes in the code of all six builds | static |
| Reading and writing in the reference build, see `save-compatibility.md` | run |
| Launcher functions named above | read in `src/launcher/profiles.*`; their tests belong to the launcher |
| Profiles from a real Windows installation | UNVERIFIED |
