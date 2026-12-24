# Lighting

How the renderer shades is described with the renderer. This page is about what AirXonix gives it (`src/presentation/surfaces.cpp`,
`effects.cpp`). Everything follows from the game's state and is blended between two steps.

## Point lights, in the order in which they are kept

`graphics.max_lights` cuts the list at the end. Light of short events may take at most a third of it.

| Light | Colour | Remarks |
|---|---|---|
| Pick-up, touched trail, explosion | of the event | 0.45 to 0.9 s, fading |
| Chaser | red | brightness follows the dome, which moves with the beep |
| Device | cold white | |
| Burning trail | orange | up to four places |
| Trail | warm white | up to eight places, from the device backwards |
| Bonuses | gold, blue, red, red, green, violet | from a height of 0.08 downwards |
| Digger | amber | |
| Burst after a lost life | colour of the original's particles | |
| Four lamps of the device | warm | small; they circle with the lamps |

With `graphics.reduced_flashing` or `graphics.reduced_effects` nothing pulses or flickers and events give no light.

## Surroundings

Sky and reflected light take about half of their tint from the average colour of the pattern below the field, the sun 6 %. Brightness is
not changed by it. The game darkens the picture through the colour of its draws (fades, and the surprise that turns the light off); field
and device follow it, balls, mines and the trail stay visible as in the original, and added light on the floor is reduced to a quarter.

## Mirrors and spheres

The scene names three horizontal planes (floor, tops, and the plane below the field) and one sphere per ball for reflections and exact shadows.

## Between two steps

`src/presentation/motion.cpp` gives the places. Balls and mines go through the point where they turned around, the device through the
middle of the cell in which it turned; its rotor and lamps keep their place around it. Nothing glides across a cut or to a new start.
