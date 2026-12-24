# Shadows

The sun's visibility is computed once per pixel in `shaders/sun.comp`; shading only reads it. Three sources are combined:

| Source | For |
|---|---|
| Shadow map | every solid object except ground, surroundings, drawn blob shadows and round objects |
| Sphere shadow | objects given as `Scene::spheres` |
| Contact march | the last bit of contact, 8 or 12 steps through the depth buffer over 0.45 object sizes, only near casters |

"Object size" is `Scene::object_size`, or a guess from the meshes when the scene does not give it. Every radius and bias is a multiple of it or of a shadow texel, so nothing depends on the scale of a particular game.

## Shadow map

- A compact scene (casters within 40 object sizes) gets **one map that fits the casters** as the sun sees them. In a scene of 0.2 units at High one texel is about 0.0001 units, 1/80 of a ball. A shadow falls straight away from the sun, so what lies outside the casters' outline is lit by definition.
- A wider scene gets two cascades side by side: radius 7 and 26 object sizes, centred ahead of the camera.
- The map's size changes in steps and its centre moves in whole texels, so edges do not crawl while objects or the camera move.
- Bias: the receiver moves along its normal by 0.6 to 2.4 texels, more where light grazes, plus a slope bias while the map is drawn.
- Blocks of 16 × 16 texels know their nearest and farthest caster within reach of the widest penumbra: fully lit and fully shadowed pixels need one look.

| Level | One map | Two cascades, each | Filter |
|---|---|---|---|
| Low | 1536 | 1024 | 3 × 3 comparison |
| Medium | 2304 | 1536 | 3 × 3 comparison |
| High | 3072 | 2048 | contact hardening, 9 search and 18 filter samples |
| Ultra | 4608 | 3072 | contact hardening, 16 search and 32 filter samples, larger sun |
| Ray traced | – | – | [ray-tracing.md](ray-tracing.md) |

## Spheres

A ball is known exactly, so its shadow is computed: the share of the sun's disc that the ball's disc covers, both seen from the pixel. It is soft with distance, sharp at the contact, free of noise and bias, and the same with ray tracing. A draw whose bounds match a sphere is left out of the maps and of the contact march automatically.

## Checked

Tests on Vulkan and OpenGL (`tests/renderer/renderer_test.cpp`), object heights 0, 0.002, 0.008 and 0.02 units in a scene of 0.2 units:

- `SpheresCastTheShadowsOfTheirMeshes`: exact shadow against shadow map, mean difference below 0.15 of 255.
- `ShadowsNeitherSpeckleNorDetach`: at every level lit ground and block tops are as bright as without shadows (no acne), and the shadow of a block begins at its foot.

Drawn blob shadows (`Surface::Shadow`) are hidden while real shadows are on, and drawn as in the original when they are off.

Limits: point lights cast no shadows. Round objects that are not spheres need the map.
