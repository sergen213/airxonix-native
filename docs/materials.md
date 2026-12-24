# Materials

Every draw of the game gets a kind of surface from the return address of its draw call (`src/presentation/draw_sites.h`, after the
catalogue in [rendering-analysis.md](rendering-analysis.md)). The renderer has one material per kind
(`runtime/axy-runtime/renderer/common/materials.h`); the pictures and colours are always the original's.

| Surface | In AirXonix |
|---|---|
| Ground | Open floor: a little glossy, strong relief from the picture |
| Block | Filled area, its walls and the frame around the field: matt, so that it differs from the floor in more than colour, with strong relief |
| Frame | The panel with the lettering on the front |
| Ball | All balls: smooth, with a clear coat |
| Vehicle | Device, chaser and digger. Lamps of the device (0.7) and the chaser's dome (0.6) have light of their own. |
| Mine | Rough |
| Bonus | Falling and lying bonuses (own light 0.12), posts of the trail (0.18) |
| Label | Rising signs and banners |
| Glow | Everything additive |
| Water | Plane below the field, see below |
| Backdrop | Floor and sky of the menus: painted light, no shadows |
| InterfaceStone, InterfaceMetal | Buttons; title, coins and rails of the menus |
| Generic | Crumbs |
| Shadow | The original's drawn silhouettes and the dark strip beside walls; left out while real shadows are on |

The painted highlights of balls and mines are left out when materials are on, because real ones take their place.

## Geometry in Enhanced

| Part | What is built |
|---|---|
| Filled area | The original paints tops first and then the floor through holes in them, without depth test. Enhanced builds a closed solid from the 64 x 64 cells: tops, walls to all sides, the frame. Edges are slanted by 0.1 cell. Outer corners seen from above have a radius of at most 0.24 cells. The wall never leaves the filled cells and is at most 0.1 cell away from the real border. |
| Rising area | Follows the game's own heights, blended between two steps |
| Floor | One flat piece at height 0, with a dark seam of one cell at the foot of walls |
| Light on walls | Slightly brighter along the slanted edge, half as bright at the foot of a full wall |
| Balls | The drawn triangles are divided 1, 2 or 3 times and pushed out to the original's radius. Texture coordinates, centre and attitude stay. |
| Device, mines, bonuses | The original's meshes; the renderer smooths them (`graphics.geometry`) |
| Crumbs and sparks | Small solid pieces at the places of the original's flat squares |

`graphics.geometry` sets the detail: off = sharp edges, original balls; low = slanted edges; medium and above = rounded corners as well.
The mesh of the field is rebuilt only when a cell or a height changes.

The floor keeps the original's lower brightness (0.8 of the tops). It is deliberately below the gloss from which the renderer draws a
mirrored view of the scene: at 1920x1080 on a GTX 1080 Ti that view cost 1.2 ms and changed the picture by 0.2 of 255 on average.

## The plane below the field

Enhanced shows it as a dark, glossy surface in the original's pattern at 0.8 of its brightness: a small moving bump, faint highlights of
the sun, and a weak reflection of the field's edge. The bump follows the time of the game, so a replay shows the same
waves. It stands still during a pause, with `graphics.calm_water` and with `graphics.reduced_effects`. Reflections need
`graphics.reflections` medium or higher. Seen from below, the field hides balls and most of the device, so they hardly appear in it.

With shadows off, the original's silhouettes stay, laid just above the new surfaces.
