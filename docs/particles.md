# Trail, capture and particles

`src/presentation/effects.cpp` adds to the original's effects in Enhanced. It compares two game states, starts events and draws them from
their start time. The game is not touched: random numbers come from a generator of the presentation, seeded with place and time, so the
same run gives the same picture.

| Event | Found by | Picture |
|---|---|---|
| Trail | trail cells in the state | light on the floor along the line, 2.6 cells to each side, brightest on the line; a pulse runs towards the device; burning cells glow orange |
| Capture | cells that became filled | a band of light runs from the device over the new cells (0.6 s) and brings out their pattern; the new border towards open floor glows for 1.3 s |
| Level cleared | change of the screen | the same band, slower, over everything that is filled |
| Bounce | speed changed sign | a few sparks away from the wall |
| Broken cell (hard ball, digger) | cell no longer filled | a puff of dust, at most three per step; the original's crumbs become solid pieces |
| Pick-up | bonus gone near the device | sparks and a ring in its colour |
| Mine lands | height reaches 0 | dust, chips of the ground and a ring |
| Trail touched | flag in the state | sparks |
| Life lost, not by time | flag in the state | flash and a ring, beside the original's shock wave |

The posts of the trail stay the original's: they mark the exact cells. Light lies flat on the surface below the balls' middle and has an
upper limit, so balls, mines and the line stay readable.

## Settings

| Setting | Effect |
|---|---|
| `graphics.trail` | off, low = steady light, medium = with pulse, high = wider, ultra = more pulses |
| `graphics.capture` | off, low, medium = weaker band, high = the cells glow on behind it |
| `graphics.particles` | pieces per event: 0, 6, 12, 18, 28. Off also leaves the original's flat crumbs. |
| `graphics.reduced_flashing` | no pulse, no flash, no ring; a captured area brightens evenly and slowly |
| `graphics.reduced_effects` | as above, and no added sparks, dust or bursts; pieces the original itself throws stay |

At most 48 events and three captures exist at a time. A cut (new level, new attempt, another screen) removes them.
