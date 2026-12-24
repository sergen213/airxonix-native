# Indirect light

| Level | Method |
|---|---|
| Off, Low | sky, surroundings and ground colour by direction |
| Medium | plus one bounce from the screen: what blocks the horizon in the occlusion pass also lends its colour, strength 0.7 |
| High, Ultra | the same at full strength |
| Ray traced | rays return the light of what they hit, also outside the picture |

The colours of the surroundings come from the pictures the game draws around the scene, from `Scene::sky` and from `Scene::ground_bounce`.

The screen-space bounce reads the previous picture, follows motion, is limited to the colours around each pixel and averaged over up to 10 frames. After a cut or a change of resolution it starts without history. Light from far away is already contained in the ambient term, so only hits within 2.5 occlusion radii add light.

Compared with a general system (probes, voxels) this fits a compact board: there are no hidden rooms to light, and everything that can bounce light onto the board is in the picture.

View: `DebugView::Indirect` shows ambient light after occlusion plus the bounce, without the surface colour.
