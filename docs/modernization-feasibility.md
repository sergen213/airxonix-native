# What can be modernised

State of 2026-12-24, before the presentation of AirXonix was finished. **Basis**: *code* = read in the original program or in this
repository; *sibling* = works in axysnake-native, which uses the same engine; *open* = has to be tried with this game.

This judgement was made while the original program still ran inside ours. Since the game was rewritten (decision 0 in
[architecture-decisions.md](architecture-decisions.md)), that runtime is only the development reference, and the game needs no `modify_ldt`.

## What the original gives us

| Property of the original | Consequence | Basis |
|---|---|---|
| Transforms, lights and clips on the CPU; Direct3D gets finished triangles | Better graphics need the engine's scene calls, not the Direct3D calls | code |
| One simulation step per picture, length from the measured time | Simulation and display must be separated by a clock of our own | code |
| One light direction plus ambient light, computed for each corner | Real lights, shadows and reflections can be added without contradicting stored light | code; how much light is painted into textures is open |
| Models are built in code from spheres, spins and plates | Round shapes can be refined; there are no model files to replace | code |
| Textures in RGB565, four pages, the largest 256×256 | Enlarging helps, new detail cannot come from the data | code |
| No blending except addition; no fog, no alpha | Few cases to reproduce for Classic | code |
| Own mixer that writes the primary buffer | Sound can be passed on as it is; separate volumes need a hook inside the engine | code |
| Keyboard state and joystick only, no mouse | A controller can drive all four directions; there is no finer steering to win | code, manual |

## Feasibility

| Goal | Judgement | Reason | Risk | Basis |
|---|---|---|---|---|
| Native start, no Wine | Yes | Same runtime runs this program | Kernels or sandboxes that block `modify_ldt` | sibling |
| Same picture as the original | Yes | Same render states as AxySnake, reference rasteriser exists | 16-bit depth and dithering differ from card to card | sibling |
| High refresh rates | Yes | Interpolation between fixed steps | Things that jump, such as captured cells, must not glide | sibling; open for this game |
| Wide screens | Yes | Projection can be widened to the sides; another project did it | Sea and backdrop end too early, the status display must move | [external research](external-research.md); open |
| Shadows, occlusion, lights, bloom | Yes | Present in the renderer for both backends | Balls and mines must stay easy to see | sibling |
| Reflections | Yes, best with a mirrored pass | Few objects and large flat areas make a second pass cheap | Captured and open areas may lie at different heights, which would need two planes or one plus rays | open |
| Ray tracing | Optional | Few triangles; works by ray query or ray tracing pipeline | Not tried on cards with ray tracing units or on AMD | sibling |
| 4K at high refresh rates | Not with every effect | axysnake-native needs 11 ms for High at 4K on a GTX 1080 Ti ([its measurements](https://github.com/sergen213/axysnake-native/blob/main/PERFORMANCE.md)) | Dynamic resolution or lower settings needed | sibling |
| HDR | Yes, in Vulkan | HDR10 output exists | Never seen on a real HDR display | sibling |
| Better textures | Moderate | Edge-directed enlargement and removal of colour steps | Learned enlargement can invent marks; results may not be shipped | sibling |
| Controller, Steam Deck | Yes | Keys are all the game needs | Nobody has tried a Steam Deck | sibling |
| Replays, ghosts, checkpoints | Yes | Time and input are ours, random numbers are the program's own | Needs proof that two runs are equal for this game | sibling; open |
| Practice mode | Yes | Checkpoints in memory | Scores made with it must not enter the tables | sibling |
| Level editor | Yes | 7,332 bytes of level data in one resource | Every rule for valid data has to be known | open |
| All six builds | Yes | One address table | Unknown builds are refused | code |
| Version 1.45 | Not now | Different program; its addresses are unknown | – | open |

## Limits we accept

- Graphics may add, never decide: no enhanced effect feeds back into the simulation.
- New enemies, bonuses or rules, as another project adds them, are not part of this one.
- Upscaling with generated pictures adds delay to a game of reactions. It is not planned.

## Order that follows from this

1. Classic picture equal to the original, with all scene calls recorded.
2. Interpolation and wide view, each with this game's special cases.
3. Mirrored pass for sea and field, then the other light effects, measured on the GTX 1080 Ti.
4. Dynamic resolution before anything that costs more GPU time.
5. Ray tracing and HDR last; both need hardware that has not been available.
