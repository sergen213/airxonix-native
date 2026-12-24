# Controllers

SDL's gamepad layer is used, so every controller it knows works, including the Steam Deck's. The first connected controller counts. When it is
unplugged during play the game is paused and the next one is taken.

## In the game

The game knows four directions and lets only one of them count, so a stick gives exactly one direction at a time.

| Control | First assignment |
|---|---|
| Left stick, direction pad | steer; move through the menus |
| A | choose |
| B | back; the game menu while playing |
| Start | pause |
| Back / View | restart the level (the game allows five for each game) |
| X | classic or enhanced picture |
| Y | next piece of music |
| Shoulder buttons | left: save a checkpoint, right: load it; practice only |

Every action can get another button or key on the launcher's page *Input*. A button belongs to one action only: assigning it takes it away from
the action that had it, and the page says so. In the settings file these are `pad.<action>` and `keys.<action>`.

| Setting | Meaning |
|---|---|
| `input.pad_dead_zone` (0.25) | how far the stick moves before it counts |
| `input.pad_snap` (0.2) | how much further the stick has to turn before the direction changes; keeps it steady near a diagonal |
| `input.rumble` (on) | vibration when an area is filled, a line is hit or a life is lost |

## In the launcher

| Control | Effect |
|---|---|
| Up, down | next or previous control; row in a list |
| Left, right | changes a value; otherwise menu on the left or page on the right |
| A | press, tick, open a list |
| B | back; closes a list or dialog |
| Shoulder buttons | previous or next page |

A button list on the page *Input* opens with A and never changes by left and right, because every step would take a button from another action.
Once a controller has been used, or in Steam's Game Mode, files and folders are chosen in a window with large rows instead of the desktop's
dialog. Saving the diagnostic report asks for a folder there.

## Verification

`tests/launcher/test_ui.cpp` presses the launcher's controller functions: every control of every page can be reached, lists open and close, and the
file window works. No physical controller has been tried: UNVERIFIED.
