# Program flow, screens and menus

Reference build (Milka English). Addresses are those of the original program; structures are in `src/game/profile_records.h`, constants in `src/reference/flow_state.h`.
Play itself is in `gameplay-analysis.md` and `input-analysis.md`.

**How it was checked.** *Code* = read in the instructions. *Run* = seen in a headless run of the original program with 8 ms per
picture and a trace of the return address of `RenderEnd`. Everything below is code and run unless a line says otherwise.

## From start to end

1. The engine (`ProtonStart`, 0x407020) reads `setup.bin`, shows the start dialog (START, OPTIONS, QUIT) and opens the window.
2. `run_game_program` (0x422360): registration check, level table, `gameinf.bin`, sounds, meshes, music, 0.8 s wait.
3. `run_main_menu` (0x411E50) until "Exit" has faded out.
4. `gameinf.bin` is written, the engine shuts down.

One game is `run_session` (0x422710):

```
main menu ── New Game ── choice of the group ──┬── levels ──┬── all done ─────┬── high scores ── main menu
                              │   ▲            │            └── no life left ─┘
                          load game            └── left by Quit or Ctrl+Q ───────────────────── main menu
```

- A game that is left through "Quit game" or Ctrl+Q does **not** reach the high-score table. Its score is lost.
- `play_level` (0x417B40) returns 1 for "next level", -1 for "left", anything else is the final score.

## Screens

Every screen is a loop that ends its picture with one call of `RenderEnd` (0x405CE0). There are exactly 18 calls, by zword and by
the disassembly. The return address therefore names the screen (`kScreenSites`).

| Return address | Function | Screen |
|---|---|---|
| 0x40F502 | 0x40E8A0 `show_high_scores` | high scores; entry of a name while the prompt cells of the text layer are not blank |
| 0x40F804 | 0x40F530 `show_game_rules` | information, page 1 |
| 0x40FE8C | 0x40F820 `show_game_objects` | information, page 2 |
| 0x410412 | 0x40FF10 `choose_controls` | custom controls |
| 0x410978 | 0x4104A0 `choose_game` | choice of the group |
| 0x410D89 | 0x4109B0 `choose_slot_and_save` | save |
| 0x4111C9 | 0x410DF0 `choose_saved_game` | load |
| 0x412483 | 0x411E50 `run_main_menu` | main menu; closing when the float at 0x43DC4C is negative |
| 0x412F20 | 0x4124A0 `run_options_menu` | options |
| 0x418D65 | 0x417B40 `play_level` | play |
| 0x41955E | 0x418E30 `run_level_clear` | level cleared |
| 0x419F65 | 0x4195D0 `run_mode_complete` | last level of the group cleared |
| 0x41AF6F | 0x41A240 `run_life_lost` | life lost; game over when `lives` is 0 |
| 0x41B543 | 0x41AFE0 `run_level_start` | the device comes down |
| 0x41BBB0 | 0x41B5B0 `show_level_title` | "Level n" over the field |
| 0x41BE24 | 0x41BC00 `show_level_title_without_blending` | the same on black; code only, needs a device that cannot blend |
| 0x41C4C7 | 0x41BE40 `run_pause` | pause |
| 0x41CE08 | 0x41C510 `run_game_menu` | menu during play |

- **Time over** has no loop. The play picture in which `player_died` is set while `time_left_ms` is 0 is the only sign: before the
  next picture the remaining time is raised to 30 720 ms and the normal sequence for a lost life runs.
- **Loading** has no picture. Textures are loaded between two screens.
- There is no notice, credits or registration screen.

## Menus

The chosen line and the "takes keys" flag are local variables; `kScreenSites` holds their stack offsets at `RenderEnd`.

| Screen | Lines | Confirm | Back |
|---|---|---|---|
| Main menu | New Game, Options, High Scores, Information, Exit | Enter, Space, Right, custom right | Escape and Backspace only move to Exit |
| Options | Game Speed, Sound Vol., Music Vol., Speech, Set Controls, Return | Enter, Space, Right, custom right | Escape, Backspace |
| Controls | four actions one after the other | Enter, after the fourth key | Escape = cancel |
| Choice of the group | five groups, LOAD GAME | Enter, Space, custom right | Escape, Backspace, custom left |
| Save, load | nine slots, Return | Enter, Space, custom right | Escape, Backspace, custom left |
| High scores | tables by Left/Down and Right/Up, round in a circle | Enter, Escape, Backspace, or a joystick input that is not assigned | the same |
| Information | two pages | any key | |
| Pause | | any key | |
| Menu during play | Quit game, Save game, Load game, Return | Enter, custom right (not Space) | Escape, custom left |

- Up and Down stop at the ends, except in the menu during play, where they go round.
- Custom keys (default A Z X C) work beside the arrows. In the choice of the group, save, load and the menu during play the arrows Left
  and Right do nothing.
- Speed and volumes change by 0.6 per ms while Left or Right is held: 1.7 s from end to end.
- Escape in the menu during play lights up "Load game" while it fades. It still means Return.
- Custom keys may be digits, letters except P, and 60 named keys (F1 to F9, Tab, Shift, number pad, joystick …). A key that is already
  used for an earlier action is ignored.
- The selection goes to line 0 in the main menu only at the start of the program; later it stays where it was. The choice of the group
  starts at the line confirmed last (`gameinf.bin`).

## Times

Menus measure `GetTickCount` between two pictures, at most 100 ms per picture (0x40E6F0). A slower machine therefore only stretches
them below 10 pictures per second.

A fade runs from 0 to 1984. **Keys count only after the fade-in: at its end the loop empties the key queue once.** A key pressed earlier is
lost, so automatic input must wait for the flag, not for a fixed time.

| Fade | Rate per ms | Duration | Pictures of 8 ms |
|---|---|---|---|
| main menu, first time after the start | 2 | 992 ms | 113 (the first picture counts 100 ms) |
| main menu, later | 4 | 496 ms | 63 |
| main menu, after the options | 7 | 284 ms | 36 |
| options in | 7, after the controls 6 | 284, 331 ms | 36, 42 |
| all other pages in | 3 | 662 ms | 83 |
| pages and main menu out | 4 | 496 ms | 62 |
| main menu to options | 7 | 284 ms | 36 |
| options out | 6 | 331 ms | 42 |
| closing | 2 | 992 ms | 125 |

In the main menu and the options a new Up or Down is taken only when the marker has arrived: 60 and 56 ms after the last one.

| Sequence | Length | Keys |
|---|---|---|
| level title | 3.8 s | not read |
| device comes down | 1.5 s | not read, but kept: Escape pressed here opens the menu in the first picture of play |
| life lost | 4 s | read by the same code as in play |
| game over | sign from second 3 | any key after second 4; ends by itself after 60 more seconds |
| level cleared | 4 s | not read |
| all levels done | 7 s after the device is up | then any key; ends by itself after 90 s |
| pause in, out | 0.54 s, 0.55 s | any key after the fade-in |
| menu during play, sliding in | 0.27 s | its own keys, once it has arrived |

These sequences use the engine's mean picture time multiplied by the speed option, cut to whole milliseconds.

## Key sequences for tests

From the start of the program to level 1 of group *g* (0 Easy, 1 Classic, 2 Modern, 3 Hard, 4 Extreme), with a fresh profile:

1. Wait for the main menu to take keys. Enter.
2. Wait for the choice of the group to take keys. Down *g* times, one key per picture is enough. Enter.
3. Level title, device comes down, then play.

With 8 ms per picture the flags are set in pictures 113 and 268 if Enter is posted in picture 120, and play begins 658 pictures after
the title. Run: all five groups. With an existing profile the choice starts at the last group; press Up five times first.

To any level: write a saved game (`save-compatibility.md`) into slot 0 before the start, then Enter, Down to LOAD GAME, Enter, Enter.
Run: all 82 levels started this way with the right number of balls, mines, chaser and digger, and after a forced completion
each one led to the next level or, for the last of a group, to the final sequence. The levels were not played.

## Leaving without losing data

What is only in memory while a screen is open, and when it is written:

| File | Written |
|---|---|
| `gameinf.bin` | after the fade-out of: choice of the group (not with Escape), save, options, controls (only with Enter); at the end of the program |
| `hscore.bin` | after the fade-out of the high-score screen, only if a name was confirmed |
| both | at once, with defaults, when missing or too short: `gameinf.bin` at the start, `hscore.bin` when the table is opened |

Run: ending the process while a name is typed, after Enter, or during the fade-out loses the score. Ending it in the options loses the
changes. The engine's message loop ignores the end message of its window, so closing the window writes nothing either (code).

An application that is asked to quit should therefore let the game walk out first (`Session::let_the_game_save`): send Escape in options, controls, save and load; on the
high-score screen send Enter for the name and then Escape (an empty name is refused; there Escape alone gives up the entry); wait until another screen is shown; then stop. During play nothing is
pending except the running game itself, which the original also loses.

## Registration, as far as it can be seen

This is about the original. The native game has no registration.

- `check_registration` (0x413170) runs once at the start. It was recognised, named and left alone.
- No screen asks for a name or code or shows a notice. The start dialog of all six builds has no such field, and no build contains such a
  text. The readme of Milka English and of the Greenstreet edition calls the program "full registered version".
- All five groups and all 82 levels are offered. Saving, loading and high scores have no condition.
- `start_round` (0x417190) can alter the score at the start of level 8 and later if the registration data are not in order. In runs of all 82
  levels with an untouched program this did not happen.
- Whether other hidden effects exist is UNVERIFIED. The application may say "no visible restrictions known", not more.
