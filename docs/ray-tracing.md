# Ray tracing

Four independent options: shadows, ambient occlusion, reflections, one bounce of indirect light. Each replaces the raster version of the same signal; everything after it (denoiser, shading) is shared. When a device cannot trace rays the raster versions are used, `Stats::ray_query` is false and one warning is logged when an option asks for rays.

## Two ways to trace

| Way | Used when | Verified here |
|---|---|---|
| `VK_KHR_ray_query` from compute shaders | the device has it | **unverified** in this project: compiled and checked by `spirv-val`, no such device on this machine |
| `VK_KHR_ray_tracing_pipeline` with one hit and one miss shader | ray query is missing | GeForce GTX 1080 Ti, driver 580.196.11 |

Both run the same shader source (`shaders/trace.glsl`). The GTX 1080 Ti has no ray tracing units; its driver traces rays with ordinary shader programs. Hardware with ray tracing units (RTX, RDNA 2 and later, Arc) is **unverified**.

## Structures

- Objects that keep their shape: one bottom-level structure per mesh content, built once, shared by all instances. A territory mesh gets a new one only when its content changes; test `OnlyChangedMeshesGetNewStructures` counts 0 builds for a still scene and 1 after one mesh changed.
- Deforming objects: one structure per object from interpolated positions, refitted every frame, rebuilt every 48 frames.
- The top level is rebuilt every frame; it has fewer than 100 instances. Moving a rigid object changes only its transformation there.
- Masks separate objects, spheres, ground and surroundings.

## Spheres and planes

- Objects given as `Scene::spheres` are not traced for shadows and occlusion: their exact result comes from `shaders/sun.comp`, free of noise and of the denoiser's delay. Reflections and bounced light do see them.
- With traced reflections no mirror view is drawn; rays from a mirror plane use the same reduced surroundings, so both ways look alike.
- Surroundings, and water far below all objects, start no shadow or occlusion rays.

## Quality

| `rt_quality` | Shadows | Occlusion, reflections | Bounce light | Rays per pixel |
|---|---|---|---|---|
| Low, Medium | half size | half size | half size | 1 |
| High | full size | half size | half size | 1 (occlusion 2) |
| Ultra | full size | full size | half size | 2 |

Hit points are lit by sun and ambient light; from High on they trace their own shadow ray. The denoiser accumulates 16 to 24 frames along the motion of each surface, rejects other surfaces by depth, and blurs in 1 to 3 steps, more where a pixel is new.
