# Materials

Every draw of the game gets a kind of surface from the return address of its draw call (`src/presentation/draw_sites.h`, after the
catalogue in [rendering-analysis.md](rendering-analysis.md)). The renderer has one material per kind
(`runtime/axy-runtime/renderer/common/materials.h`); the pictures and colours are always the original's.

| Surface | In AirXonix |
|---|---|
| Ground | Open floor. Matt, so that it differs from the filled area in more than colour. |
| Block | Filled area, its walls and the frame around the field: satin |
| Frame | The panel with the lettering on the front |
| Ball | All balls: smooth, with a clear coat |
| Vehicle | Device, chaser and digger. Lamps of the device (0.7) and the chaser's dome (0.6) have light of their own. |
| Mine | Rough |
| Bonus | Falling and lying bonuses (own light 0.12), posts of the trail (0.18) |
| Label | Rising signs and banners |
| Glow | Everything additive |
| Backdrop | Plane below the field, floor and sky of the menus: painted light, no shadows |
| InterfaceStone, InterfaceMetal | Buttons; title, coins and rails of the menus |
| Generic | Crumbs |
| Shadow | The original's drawn silhouettes and the dark strip beside walls; left out while real shadows are on |

The painted highlights of balls and mines are left out when materials are on, because real ones take their place.

## Geometry in Enhanced

| Part | What is built |
|---|---|
| Filled area | The original paints tops first and then the floor through holes in them, without depth test. Enhanced builds a closed solid from the 64 x 64 cells: tops, walls to all sides, the frame. Edges are slanted by 0.1 cell. Outer corners seen from above have a radius of at most 0.24 cells. The wall never leaves the filled cells and is at most 0.1 cell away from the real border. |
| Rising area | Follows the game's own heights, blended between two steps |
| Floor | One flat piece at height 0 |
| Balls | The drawn triangles are divided 1, 2 or 3 times and pushed out to the original's radius. Texture coordinates, centre and attitude stay. |
| Device, mines, bonuses | The original's meshes; the renderer smooths them (`graphics.geometry`) |
| Crumbs and sparks | Small solid pieces at the places of the original's flat squares |

`graphics.geometry` sets the detail: off = sharp edges, original balls; low = slanted edges; medium and above = rounded corners as well.
The mesh of the field is rebuilt only when a cell or a height changes.

With shadows off, the original's silhouettes stay, laid just above the new surfaces.
