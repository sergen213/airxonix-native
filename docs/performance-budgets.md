# Performance of the renderer

GPU milliseconds from timestamps on a GeForce GTX 1080 Ti (driver 580.196.11), offscreen, a real frame of level 1 with two balls, the device, a mine and six bonus symbols. Repeat with
`scripts/gpu.sh axy-frame-view --loop 120 --size 1920x1080 --set key=value … file.frame` (medians) or `--times` (one picture).

## 1920 × 1080, before and after

"Before" is the renderer as it was forked. "Same input" gives it nothing new. "Everything" adds what this project uses: tagged surfaces, spheres, polished ground and tops, moving water, three mirror planes.

| Preset | Before | Same input | Everything |
|---|---|---|---|
| Classic | 0.05 | 0.05 | 0.06 |
| Low | 0.51 | 0.49 | 0.68 |
| Medium | 1.12 | 1.01 | 1.26 |
| High | 1.43 | 1.31 | 1.75 |
| Ultra | 2.19 | 1.97 | 2.76 |
| Ray Tracing High | 3.66 | 2.75 | 3.80 |
| Ray Tracing Ultra | 5.85 | 4.17 | 7.59 |

The gain with the same input comes from surroundings that no longer take part in occlusion, shadows and rays (they lie behind everything). Other programs used the machine during some runs; differences below 0.05 ms mean nothing.

| Pass, 1080p | High before | High, everything | Ultra before | Ultra, everything |
|---|---|---|---|---|
| Shadow maps | 0.09 | 0.10 | 0.22 | 0.23 |
| Depth and normals | 0.13 | 0.14 | 0.14 | 0.15 |
| Sun visibility, with spheres | 0.20 | 0.26 | 0.22 | 0.39 |
| Ambient occlusion and bounce light | 0.32 | 0.21 | 0.57 | 0.36 |
| Screen-space reflections | 0.09 | 0.11 | 0.24 | 0.26 |
| Mirror views and planes | – | 0.16 | – | 0.40 |
| Shading | 0.32 | 0.48 | 0.42 | 0.59 |
| Resolve, scene history, bloom, tone mapping, composition | 0.27 | 0.27 | 0.36 | 0.36 |

## 3840 × 2160

One picture, High with everything: **5.72 ms**, 1.0 GiB of video memory.

| Pass | Measured | Provisional budget for 240 Hz |
|---|---|---|
| Depth and normals | 0.47 | 0.30 |
| Shading | 1.68 | 0.95 with dynamic lights |
| Shadow maps and sun visibility | 1.09 | 0.45 |
| Ambient occlusion and bounce light | 0.75 | 0.35 |
| Reflections: rays, views, planes, scene history | 1.02 | 0.45 |
| Resolve, bloom, tone mapping, composition | 0.68 | 0.55 |
| Interface | 0.02 | 0.15 |
| Total | 5.72 | 4.17 |

The budget belongs to a Radeon RX 7900 XTX. That card was not available, so 4K at 240 Hz is **unverified**. This card reaches 4K at 120 Hz (8.33 ms) with High. It has no ray tracing units; the ray tracing rows say nothing about cards that do.

## No stalls, no garbage

- Every pipeline the current options can ask for is made before their first picture, and kept on disk (`pipelines.vkcache`). Test `NothingIsCompiledInTheMiddleOfAGame`: the first glow, polished floor and ball create none.
- A steady picture allocates nothing on the heap. Test `SteadyPicturesAllocateNothing`: 0 allocations in 20 pictures, both backends.
- Meshes and textures are found by content: what stands still is uploaded once. Buffers of a frame come from reused, persistently mapped memory.

## Dynamic resolution

`Options::dynamic_resolution` lowers the scale of the scene, never of the interface, while the smoothed GPU time is above 95 % of `target_frame_ms`. Steps of 10 % down to `lowest_scale`; down after about 20 pictures, up only after 180 pictures during which the larger size is expected to need less than 80 % of the target. Single slow pictures do not count. Tests `DynamicScale.*`; in a window with a target of 0.7 ms it settled within 400 pictures and stayed. It never touches the simulation.

## Latency

`Options::low_latency`: with vsync `draw()` returns when its picture is on the display (`VK_KHR_present_wait`, where the driver has it), without vsync when the GPU has finished it, so no picture waits in a queue. Measured in a private desktop session only; the latency on a real display is **unverified**.
