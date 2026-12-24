# The renderer

How the code behind `runtime/axy-runtime/renderer/renderer.h` draws. It knows no game: everything about one arrives in `Scene`.

## Parts

| Folder | Content |
|---|---|
| `common/` | everything both backends share: meshes, interpolation, materials, textures, and `frame_renderer.cpp`, which draws a frame through the small interface in `device.h` |
| `vulkan/`, `opengl/` | one implementation of `device.h` each; no drawing technique lives here |
| `shaders/` | one set of GLSL sources for both; `api.glsl` holds the differences |
| `texture_cache.h` | enlarged textures on disk, its own library `axy_texture_cache` without a graphics API |

`open_window` with `Backend::Auto` tries Vulkan, then OpenGL. `open_offscreen` takes the same choice and needs no window.

## Three ways to draw

| Path | When | Content |
|---|---|---|
| Original | Classic, `smooth` off | the engine's transformed triangles (`tl_*` in `gfx/frame.h`) in order |
| Smooth Classic | Classic, `smooth` on, or an option that needs geometry | recorded world geometry with the original's shading, interpolated |
| Enhanced | `enhanced` on | linear light, everything below |

Interpolation (`common/prepare.cpp`): draws are matched by source, occurrence and vertex count, else by the nearest instance of the same mesh within `Scene::teleport_distance`. Anything that moved further, and every `discontinuity`, shows the new step at once. `Scene::placed` overrides the straight line for objects that turned between two steps.

## What a scene can tell

| Field | Meaning |
|---|---|
| `surfaces` | one `SurfaceTag` per world draw: material class, interface or not, `polish`, `glow` |
| `meshes`, `hidden` | geometry that replaces recorded draws; found again by content |
| `lights` | point lights |
| `spheres` | round objects: exact shadow and occlusion |
| `mirrors` | horizontal planes that reflect |
| `object_size` | usual diameter of a moving object, the scale of every radius and bias |
| `water_seconds` | moves `Surface::Water` |

Material classes and their numbers are in `common/materials.h`. `Backdrop` keeps its painted light and lies behind everything, whatever depth its few large polygons claim; `Water` is a backdrop with real depth, waves and a mirror. The colour the game draws an object with also scales its gloss, so an object faded to black is black.

## Agreement with the reference

`gfx::rasterize` is the reference. Mean absolute difference per channel (0..255), and share of pixels off by more than 8, over five frames recorded from the game at 1280 × 960 without the outermost two pixels (`AXY_FRAMES_DIR=… axy_renderer_tests`), the same on both backends:

| Path | Mean difference | Pixels off by more than 8 |
|---|---|---|
| Original | 0.030 … 0.036 | below 0.001 % |
| Smooth Classic, in play | 0.07 … 0.08 | 0.001 % |
| Smooth Classic, main menu | 0.31 | 0.33 % |

The engine interpolates distance linearly on the screen, which places large polygons too far away. Smooth Classic and Enhanced use exact depth. In Enhanced surroundings are put behind everything for this reason: the menu's sky would otherwise hide three objects.

## A frame in Enhanced

1. Upload of new meshes and textures.
2. Acceleration structures (only with ray tracing).
3. Shadow map fitted to the scene, then blocks with the nearest and farthest caster.
4. Front surfaces: depth, normal, roughness, motion, and a code for what the pixel needs; distance mips.
5. Sun visibility with sphere shadows and sphere occlusion; ambient occlusion with one bounce; screen-space reflections; mirror views and their lookup.
6. Shading with 1 to 8 samples per pixel, additive draws and particles, resolve weighted by brightness so that bright edges stay smooth.
7. Half-size copy for the next frame's reflections and bounce light.
8. TAA (optional), bloom, tone mapping, FXAA or SMAA (optional), FSR 1 or supersampling, sharpening.
9. Interface at native resolution in display values.
10. Composition, dithering, overlay sprites.

What belongs to the interface layer: every draw tagged `interface`, and every transformed draw after the first 3D object, wherever in the frame the game drew it. Transformed draws before it lie behind the scene. The layer stores colour and "how much of the scene shows through", so additive text and pictures with alpha look as they did in the frame buffer.

Tone mapping leaves colours up to 0.72 of white unchanged and compresses only what is brighter. Bloom starts at 0.95 of white.

TAA drops the past where something stood in front in the last picture, and trusts it little on the outline of moving objects and at speed. Test `FastObjectsLeaveNoTrail`: a ball that moves more than ten pixels per picture leaves nothing above 8 of 255 behind.

Details: [shadows](shadows.md), [ambient occlusion](ambient-occlusion.md), [indirect light](global-illumination.md), [reflections](reflections.md), [ray tracing](ray-tracing.md), [performance](performance-budgets.md).

## Debug views

`Options::debug_view` shows one part of the scene instead of the picture: albedo, normals, wireframe, ambient occlusion, sun shadow, indirect light, reflections, influence of point lights, depth. Values are shown as they are, without exposure, bloom and tone mapping; transparent draws are left out. A part that is switched off shows its neutral value.

## A lost device

After the first loss the device is opened again. After a second one within five minutes only the Classic picture is drawn (`Stats::classic_only`), whatever the options ask for; after a third the renderer gives up with an error. A reset can take the whole desktop with it, so the same picture is not tried again and again. `common/loss_policy.h`, tests `LossPolicy.*` and `DeviceLoss.*`.

## Vulkan

- Vulkan 1.3 with dynamic rendering, synchronization2, partially bound descriptors; one graphics queue, two frames in flight. libvulkan is loaded at run time.
- One instance lives for the whole process: after `vkDestroyInstance` the NVIDIA Wayland driver 580.196.11 crashes when a swapchain of another instance is destroyed.
- SPIR-V is compiled at build time, validated with `spirv-val` and embedded.
- `AXY_VK_VALIDATION=1` loads the validation layer with synchronisation checks. All renderer tests, and a window in a private Wayland session with changes of vsync, latency mode, size and scale, gave 0 messages.

## OpenGL

- OpenGL 4.5 core with direct state access. libGL and libEGL are loaded at run time. Without the headers `GL/glcorearb.h` and `EGL/eglext.h` the program is built without this backend.
- Same features as Vulkan except ray tracing (ignored with a log line) and HDR output (SDR is used, with a log line).
- `AXY_GL_DEBUG=1` asks for a debug context and logs its messages; 0 in the same checks.
- Compared with Vulkan on the same device (test `Backends.DrawTheSamePicture`, synthetic scene, 960 × 720): mean difference 0.016 for Low and Medium, 0.06 to 0.07 for High and Ultra, at most 0.0001 % of the pixels off by more than 8.
- Mesa drivers are **unverified** in this project.

## HDR

With Vulkan, `hdr` on and HDR10 (ST 2084) offered by the window the picture is encoded as PQ with BT.2020 primaries; otherwise SDR is used and `Stats::hdr` is false. `reference_white` and `peak_white` 0 mean: what SDL reports for the window (white level and headroom), else 203 and 1000 nits. A test checks the encoding (203 nits land on code value 0.58). Output on a real HDR display, and the reported levels, are **unverified**: none was available.

## Enlarged textures

`TextureCache` doubles or quadruples the user's own textures in the background and keeps them on disk. Pictures that went through 16 bits per pixel have steps of 8 in 255; those are smoothed first, by no more than the half step that was lost, so that enlarging does not turn them into terraces. `limit_bytes` keeps the cache small: outdated files go first, then the ones not used for longest. A texture marked `fine` was drawn for this program and changes often; it is never enlarged. Whoever asked for an enlargement and no longer wants it calls `forget()`, otherwise the finished picture stays in memory.
