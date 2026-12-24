# Ambient occlusion

Two parts that never count the same object twice.

**Spheres** (`Scene::spheres`): the share of the hemisphere above a pixel that a ball fills, from the formula for a sphere partly below the horizon (Inigo Quilez, "sphere ambient occlusion"). Full resolution, no samples, no noise, no history: a fast ball leaves no trail. It ends smoothly at 7 radii. Computed together with the sun's visibility in `shaders/sun.comp`.

**Everything else**: horizon-based occlusion (GTAO) at half resolution, radius 1.1 object sizes, then an edge-avoiding blur that compares planes and a depth-aware lookup in the shading pass. Pixels of round objects are recognised by a code in the normal target; they still give bounce light but do not occlude here.

| Level | Directions × steps |
|---|---|
| Off | neither part |
| Low, Medium | 2 × 3 |
| High | 3 × 4, or 2 × 4 when bounce light accumulates over frames |
| Ultra | 4 × 6 |

- Occlusion applies to ambient light and reflections only, never to the sun, so there are no dark outlines in sunlight.
- Bright surfaces are darkened less (light between neighbouring bright surfaces).
- The engine bakes no occlusion; the recorded falloff is a light effect and is not counted twice.
- Surroundings, and water far below all objects, are skipped.
- With ray-traced occlusion the spheres stay analytic; rays only look for the other objects.

Test: `SpheresDarkenTheirContactLikeRaysDo` (contact darker, open ground unchanged). View: `DebugView::AmbientOcclusion`.
