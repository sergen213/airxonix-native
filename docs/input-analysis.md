# Input in play

Evidence levels: see `simulation-analysis.md`. Function: `read_play_input` (0x417800), once per step, also during the first 4 000 ms of the
death sequence.

## Sources

- `KeyState` (0x44B31C): 256 bytes, bit 7 = held, index = virtual key code, updated by the window messages.
- The key queue: `GetKey` (0x4090E0) returns one code per call or 0. It holds seven keys; more are lost.
- Joystick: if enabled, `AxJoyWork` first turns it into key codes.

Each step takes **one** key from the queue and looks at the held keys.

## Direction flags

`input_forward` (+z), `input_backward` (-z), `input_left` (-x), `input_right` (+x) at 0x577EF0 – 0x577EFC. Each direction has the arrow key and one key of the
player's choice (0x5B1CD4 – 0x5B1CE0).

**No trail** (`trail_active` = 0): the flags are set from the held keys in every step.

- Forward or backward held: left and right are ignored.
- Both keys of one axis held: they cancel each other, the player stays. The speed still rises.
- Released: the player stops at the next cell.

**Drawing a trail**: held keys do not matter. A direction key taken from the queue sets its flag and clears the other three. Without a
press the last direction goes on, so the key can be released.

- The flags at the start of a trail are those of the held keys and stay until the first press.
- A press opposite to the movement changes nothing: 0x417E25 compares it with the last direction and moves on. *Measured.*
- At most one press per step is used, and a direction is used only when a cell is reached. Of two quick presses within one cell
  the later one wins; the earlier one has no effect. A tight U-turn needs at least one cell between the two presses.
- Two presses that lead around can hit the own trail and kill (*measured*).
- When the trail ends, the held keys count again from the next step.

If the flags at the start of a trail contained two directions, both would be applied and the trail would jump over a corner. This cannot
happen: vertical flags clear the horizontal ones at the start, and opposite keys do not start a trail (inferred).

## Other keys

| Key | Code | Effect |
|---|---|---|
| Escape | 0x1B | leave dialogue |
| Backspace | 0x08 | restart the level with the lives and score of its beginning, if restarts are left; no question |
| P, Pause | 0x50, 0x13 | pause |
| F2, F3 | 0x71, 0x72 | save, load |
| Ctrl + M | | next music track |
| Ctrl + Q | | leave without a question |
| Ctrl + R | | new game in the same mode, 5 restarts |

Saving stores mode, level number, and the score and lives **of the beginning of the level**, not the current ones.

## Pause

The pause (0x41BE40) stops the loop of `play_level`. Clock, enemies, bonuses and effects stand still. The queue is emptied when it starts, when the
sign has arrived and when it ends; any key ends it. The pause draws pictures of its own, so the frame clock runs on and the first step
afterwards has a normal length.

The dialogues behave in the same way. Their exact handling belongs to the documents on program flow.

## For modern controls

- Direction changes while drawing are events, on filled ground they are states. A controller or key binding has to deliver both: key
  down and up in `KeyState` and one press in the queue.
- Collecting input more often than once per step cannot give more turns than the original: one press per step, one turn per cell.
- A stick should send a press only when its direction changes; repeated presses fill the queue of seven and delay the next turn.
