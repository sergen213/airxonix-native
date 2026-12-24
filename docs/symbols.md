# Names of the original program

[`docs/data/airxonix-1.37-symbols.json`](data/airxonix-1.37-symbols.json) holds the names we gave to the functions, parameters, local variables, global variables, structures and fields of AirXonix 1.37 (Milka, English). It contains our words and addresses only, no code and no texts of the game.

## Conventions

| Item | Style | Example |
|---|---|---|
| Engine function | AxySoft's own name or in its style | `RenderObject` |
| Game function | verb in snake_case | `capture_enclosed_regions` |
| Variable, parameter, field | noun in snake_case | `burst_time_left_ms` |
| Structure | PascalCase | `ModelObject` |
| DirectX method | Microsoft's name | `CreateSoundBuffer` |
| C runtime | `crt_` and the name of the library | `crt_sprintf` |
| D3DX | the name of the library, or `d3dx_` / `dxt_` and our description | `D3DXCreateTexture`, `d3dx_lock_surface` |

- `_maybe` at the end marks a guess.
- A local that has two jobs in the compiled code has both in its name: `elapsed_or_cosine_yaw`.
- A comment has one or two lines in our own words. It never quotes a text of the game.
- The registration check is recognised by name and left alone.

## Using the table

The names live in zword, a decompiler that keeps names in a store, and are exported from there. `zword-mcp` must be on the path and the program in `~/zword/samples/airxonix/`.

    tools/re/symbols.py export     # zword -> table
    tools/re/symbols.py import     # table -> zword
    tools/re/symbols.py check      # what has no name or breaks a convention
    tools/re/symbols.py listing    # readable C of engine and game

- `import` is for an empty store: `--store DIR`. It accepts the reference build only, under any file name, and compares the result with the table at the end.
- `check` ends with 0 when engine and game have nothing left to name. `--all` prints every finding.
- `listing` writes to `.local/re/readable/`, sorted by area, with `index.txt`, `types.h` and `globals.txt`. This is the game's code: **never commit or publish it.** `--work DIR` keeps the Ghidra project and makes the next run faster; the path must not contain a folder that starts with a dot.

## Why the listing comes from Ghidra

zword 0.2.4 does not translate x87 instructions, and nearly all arithmetic of the game is x87. `tools/re/ListProgram.java` therefore gives the names, types and signatures of the table to Ghidra (`/opt/ghidra`, change it with `--ghidra`) and prints its result. Ghidra splits locals in another way than zword, so the table has two sets of local names: `variables` for zword and `listing_names` for the listing.

In zword's own pseudocode some words cannot be renamed, such as `unknown_esp_...`, `stack_8` and `__opaque`. They stand for registers and stack slots it could not follow, not for variables without a name.
