# Editor and custom levels

`airxonix-editor` looks into your AirXonix installation and lets you make levels of your own. It reads the original files and never changes them.
Start it from the launcher or directly:

```
airxonix-editor [--page NAME] [--open WHAT] [--3d] [--game-dir DIR] [--config-dir DIR] [--data-dir DIR] [--screenshot FILE.png]
```

Without `--game-dir` it uses the installation chosen in the launcher.

| Page | Shows | `--open` takes |
|---|---|---|
| `resources` | every picture, sound, piece of music and program resource, with preview, relations and findings | an id such as `texture/ball` |
| `meshes` | the 3D objects of one picture of the game: texture, wireframe, normals, bounds | a `.frame` file |
| `levels` | the 82 original levels, read-only: map, 3D view, numbers, checks | mode and number, such as `3/12` |
| `simulation` | the game step by step, live or from a recording | a `.axxtrace` file |
| `replays` | recorded sessions and what is in them | a `.axyreplay` file |
| `graphics` | one picture of the game: original beside Enhanced, features, times, lights, textures | a `.frame` file, or a replay with a step: `run.axyreplay@1200` |
| `custom` | the level editor | a `.axxlevel` or `.axxpack` file |

Views zoom with the wheel and move by dragging; a double click fits them again.

*Start the game*, *Take from the game* and *Check in the game* run the game in the background, without window and sound (`airxonix-trace`).
They use a save directory of their own, so profiles and high scores are not touched.

## Making a level

1. Open *Custom levels*. An empty field with two balls and a mine is ready to play.
2. Draw. Tools: Select (V), Fill (F, right button opens cells), Erase (E), Square (R), Circle (C), Soft ball (B), Hard ball (H), Start (A).
   Press at the centre of an obstacle and drag to its size. Drag on after placing a ball to give its direction; later drag the blue dot of the selected ball.
   Hold Alt while dragging to ignore snapping. Arrow keys move the selected object.
3. With Select, drag over cells to choose an area, then copy, cut and paste it. Undo goes back to the last opening of the file.
4. Set numbers, time, goal, first bonuses and pictures on the right.
5. Read the list below the map. A click shows the place. A level with errors cannot be started, because some of them would make the game hang.
6. *Check in the game* (F6) starts the level in the game in the background and shows its picture. *Playtest* (F5) starts the game with the level in practice mode.
7. Save. Levels are kept in `~/.local/share/airxonix-native/levels`. *Package* puts several into one `.axxpack` file.

To play a level later: `airxonix-native --custom-level FILE`. **Choose any mode in the game's own menu; its first level is yours.** The levels after it are the
original ones.

### What can be set

| Setting | Range | Remarks |
|---|---|---|
| Filled ground | any of the 64 × 64 cells | the outermost cells are always filled. *Size of the field* fills everything outside a smaller rectangle |
| Obstacles | 5 squares or circles | *Obstacles to cells* turns them into drawn ground and makes room for more |
| Balls | 16, soft and hard together | speed 1 to 127 cells per second, 8 to 18 in the original. All balls have the same speed |
| Places of balls | cell and direction | balls without a place are put down at random, as in the original |
| Mines | 8, speed as for balls | they always drop in behind the far edge |
| Chaser, digger | speed 0 (none) to 127 | the digger opens ground already while the level is shown, so the field is no longer quite as drawn when play begins |
| Start of the player | any filled cell, or outside the field | |
| Time limit | 5 to 99 | one unit is 1.024 s, as on the game's panel |
| Part to capture | 1 to 100 % | of the original's own goal for this ground. The panel counts to 100 for this part |
| First bonuses | 0.1 to 1000 s, or as in the original | places are random; bonuses after the first are the original's |
| Pictures | one of 12 sets, or by chance | background, open and filled ground from the player's own copy |

With given places, the balls wait until the player takes over. Otherwise they already move while the level is shown, as in the original.

Fixed in the game and not changeable: size of the grid, speed of the player, places of mines, digger, chaser and bonuses, lives, shapes and light. Pictures of one's own are not possible.
After a lost life the player comes back at the middle of the near edge.

### Checks

| Code | Meaning |
|---|---|
| `count`, `obstacle` | more balls or mines than the game has room for; an obstacle that would be written outside the field |
| `no-room` | the game would look for a place for a ball forever. Give every ball a place, or open more ground |
| `no-open-area`, `goal` | nothing to capture, or too little for this many enemies |
| `ball-start`, `ball-starts`, `start` | a ball without open ground around it, more places than balls, a player on open ground |
| `speed` | 0 is an error; faster than the player is a warning |
| `time-limit`, `percent`, `bonus`, `environment` | a value outside its range |
| `straight-ball`, `overlap`, `no-ball`, `no-ball-region`, `name` | playable, but perhaps not what was meant |
| `copy` | the ground is that of an original level |

## File format

`.axxlevel` is JSON in UTF-8. Everything except `format` and `version` may be left out. Cells count from the near left corner, x to the right and z away from the viewer.

```json
{
 "format": "airxonix-level", "version": 1,
 "name": "Garden", "author": "me", "description": "",
 "balls": {"speed": 12, "soft": 2, "hard": 1, "starts": [{"kind": "soft", "cell": [10.5, 40.5], "heading": 30}]},
 "mines": {"speed": 10, "count": 2},
 "chaser": {"speed": 0}, "digger": {"speed": 0},
 "obstacles": [{"shape": "rectangle", "centre": [20, 20], "size": 4}, {"shape": "circle", "centre": [44, 20], "size": 6}],
 "player": {"start": [20, 20]},
 "goal": {"time_limit": 60, "required_percent": 100},
 "first_bonuses_ms": {"score": 3000},
 "environment": 3
}
```

- `starts`: at most as many of each kind as `soft` and `hard` say. The middle of a cell is at .5. `heading` is in degrees, 0 = to the right, 90 = away from the viewer.
- A `rectangle` covers the cells from centre − size to centre + size − 1 in both directions, a `circle` those nearer to the centre cell than size.
- `filled_cells` is a list of 64 lines with 64 characters each: `#` is filled, `.` is not. The first line is the far edge. Border and obstacles need not be repeated.
- `player.start` is a cell from −4 to 67. Without it the player begins at (32, −3).
- `first_bonuses_ms` knows `score`, `time`, `life`, `slow`, `accelerator` and `surprise`; 0 or nothing leaves the time to the game.
- `environment` is 1 to 12; 0 or nothing leaves the choice to the game.
- Files of a newer version are refused, files with wrong values as well, with the name of the field.

`.axxpack` is a zip file with `pack.json` (`format` `airxonix-pack`, `version`, `name`, `author`, `description`, `levels`: list of file names) and the levels it lists.
It holds only text written by the editor. Levels name pictures by number, so no part of the game is passed on. Copies of original levels and levels with errors are not packaged.

## Simulation page

*Start the game* begins the first level of the chosen mode, or a level of your own, and stops it at the first step of play.

- *Run*, ▶ (one step) and *Steps* let the game go on; the speed can be chosen. Click into the field to steer with the arrow keys, or tick *Plays by itself*.
- The slider goes back through all steps received so far. ▶ at its end makes a new step.
- Tables show state, timers, places, speeds and directions, bonuses, and the history of input, bounces, trail, captures, bonuses and deaths. A click on an event goes there.
- Layers: directions, bonuses, contacts of the last second, paths, connected regions.
- *Save recording* writes everything to an `.axxtrace` file, which can be opened again without the game.

## Graphics page

Shows one picture twice: on the left as the original drew it, on the right as Enhanced draws it. Drag the line between them; the wheel zooms.

Where the picture comes from:

- *Start the game* runs the first level in the background and stops at its first step. *Go on* plays the chosen number of steps and takes the next picture.
- *Open replay…* plays a recording in the background up to the step given beside it. The page says so if the game went another way than when it was recorded.
- *Open frame…* opens a file written by `airxonix-trace --frame N:x.frame`. The files `x.states` and `x.previous.frame` beside it belong to it: they hold the state of the game
  during the last seconds. Without them Enhanced has no lights, no rebuilt field and no effects, and the *Time* tab says that the state is missing.

What can be looked at:

- *Features* starts from a preset; every part of the light can be switched off and on. Ray tracing can only be chosen if the graphics card supports it.
- The list beside the preset shows one part alone: surface colour, normals, wireframe, ambient occlusion, sun shadow, indirect light, reflections, lights only, depth.
- *Show places of lights* draws every light with its radius over the picture; a click in the *Lights* tab marks one.
- *Time* has the time each pass took on the graphics card, *Materials* what the picture is made of, *Textures* the pictures it uses.

Times belong to one picture drawn on its own, not to a running game: use them to compare features with each other. Some effects gather light over several pictures, therefore drawing
the same moment again can differ slightly in a few pixels.

Enhanced is drawn by a program of its own, `airxonix-render`. If the graphics driver fails, the page shows the reason in place of the picture, the original stays, and *Draw again* starts
the program anew. Nothing uses the graphics card before the first picture is loaded.

`airxonix-trace` can be used on its own; `airxonix-trace --help` lists its options. An `.axxtrace` file has one JSON object per line: a header, then one line per recorded step with
clock, score, player, trail, enemies and bonuses, and the cells of the field that changed. `airxonix-render --help` describes the program behind the graphics page.
Recordings and frame files contain data of your copy of the game: keep them to yourself.

## How a level gets into the game

The game sets the round up as always, with your level in place of the first one of the chosen group (`Game::custom_level`). What a level record of the original cannot hold, that is drawn cells, places of balls,
time, goal, start and first bonuses, is put into the round while it is set up (`src/game/custom_round.cpp`). This works with the data of all six known editions; nothing in your installation is changed.
