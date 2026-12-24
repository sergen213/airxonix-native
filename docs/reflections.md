# Reflections

Every glossy surface reflects a procedural environment first: sky, the average colour of the surroundings at the horizon, ground. What is known better replaces it:

| Level | Mirror planes | Screen-space rays |
|---|---|---|
| Off | – | – (no environment either) |
| Low | – | – |
| Medium | half resolution | only when the scene has no active mirror plane: 14 steps, half resolution |
| High | half resolution | for all other glossy surfaces: 24 steps, half resolution |
| Ultra | full resolution | the same at full resolution |
| Ray traced | – | – ([ray-tracing.md](ray-tracing.md)) |

## Mirror planes

`Scene::mirrors` names up to three horizontal planes: height, extent, and the height above the plane at which reflections have faded (4 object sizes by default). For each plane the scene is drawn once more, turned over at the plane, with sun, ambient light, point lights, own light, glows and particles, but without shadows and gloss.

- A view is drawn only while something on its plane is glossy enough (`mirrors()` in `common/materials.h`: reflection weight × (1 − roughness) > 0.2) and the camera is above it. A matt board costs nothing.
- Blur follows roughness **and** height: 8 looks find how high the reflected thing stands, 12 looks average a disc of the matching size. What touches the plane is sharp at the contact. There is no randomness and no history, so the picture stands still and nothing trails.
- The relief of the surface bends the reflection.
- A plane shows only 40 % of the even environment: a uniform shine over a whole floor would wash out its colour.
- A plane below the ground (water) sees the underside of the board. The views have the same projection as the picture, so a pixel finds its reflection at its own place.
- `SurfaceTag::polish` moves a surface between fully matt (−1), its material (0) and polished (1).

## Compared with screen-space rays

GeForce GTX 1080 Ti, 1920 × 1080, polished ground and block tops, median of 118 frames, milliseconds:

| | High | Ultra |
|---|---|---|
| Screen-space rays for everything | 0.22 | 0.61 |
| Two mirror planes, rays for the rest | 0.22 (0.07 views, 0.03 lookup, 0.12 rays) | 0.57 (0.16, 0.10, 0.31) |

The cost is the same, the picture is not:

- Rays know only what is on the screen and in front: they miss the upright sign and lose the lower half of what is reflected, because the camera sees objects from above and the floor sees them from below. Planes show both, at the place where ray tracing puts them.
- Rays need up to 10 frames to settle and read the previous picture; planes are complete in the first frame.
- Medium has both reflections and no rays at all when a plane is active.

Test `PolishedGroundMirrorsWhatStandsOnIt`: a ball is found at its mirror image; with a matt floor no view is drawn; planes and traced rays differ by less than 1.5 of 255 on average.

## Other surfaces

- Reflections on coloured surfaces take on 75 % of the surface's hue. Without this the sky would turn red pale mauve.
- Reflections are reduced by occlusion and by the falloff, and by the colour the game draws an object with: an object faded to black does not shine.
- `Surface::Water` keeps its painted light and adds slow waves, highlights and its mirror plane. `Scene::water_seconds` moves the waves and freezes them when it stands still; they repeat without a seam after 1000 s.

View: `DebugView::Reflections`.
