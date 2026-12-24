# How AirXonix draws

AirXonix 1.37, Milka English build; other builds through `src/formats/builds.*`. Names of addresses are those of `src/reference/model_state.h`
and `src/reference/field_state.h`. **code** = read from the machine code, **run** = seen in recorded frames of the running program.
What the engine does below this level is in `directx-analysis.md`.

## Principle

- Every screen is a loop with one `RenderBegin` and one `RenderEnd`. The 18 return addresses of `RenderEnd` tell which screen runs (`kScreenSites` in `src/reference/flow_state.h`).
- All models are assembled once at the start from spheres, spun outlines and plates, with fewer corners if "high-quality objects" is off. There are no model files. (code)
- A model has model vertices, a turned copy and a lit draw list (`GuestObject`). Two ways lead to the draw list: `TransformObject` (matrix, then light) or
  `RotateObjectX/Y/Z` followed by `LightObject`. The second way is used for the player's rotor, the chaser, the rising signs, "pause", "game over" and "level".
- `RenderObject` receives the draw list and a position that is added to every vertex. Pixel = texture × `SetRGB` × `kPictureBrightness` × vertex shade.
- Objects are identified by the return address of the draw call, then by the mesh pointer.

## Units and field

| Thing | Value |
|---|---|
| Field | 64 × 64 cells of 0.003125 units, x and z from 0.4 to 0.6 |
| Open floor | y = 0 |
| Filled ground | y = 0.008; an area that was just captured rises there from 0 |
| Frame | x and z from 0.3875 to 0.6125 at y = 0.008; its inner edge lies at 0.4 and 0.6 |
| Moving background | y = −0.04, a ring that is always seen through the plane of the frame |
| Ball radius 0.0048 to 0.005, mine 0.0033 without spikes, player 0.005 | |
| Angles | `SetCamera` and `RotateMatrix…`: 2 048 per turn. `RotateObject…`, `CreateLight`: radians |

## Camera and projection

- Left-handed, x right, y up, z forward. 90° horizontally on every resolution, so 73.7° vertically at 4 : 3. `SetProjection` runs once at the start with the screen size. (code)
- During play: position x = 0.45 + (player x − 0.4) / 2, y = 0.103, z = 0.35 + (player z − 0.4) / 2, pitch −302 (53.1° down), no yaw.
  The camera moves half as far as the player. The surprise bonus can pull it back or roll it (`kCameraPullBack`, `kCameraSwayRoll`). (code, run)
- Level title: starts from y = 0.423, z = 0.4, pitch −450, and moves to the play position. Level start and lost life change the height with the player.
- Banners, the pause sign and the game menu are drawn with a second camera at the origin that looks straight down (pitch −512; −500 for pause and game menu,
  −510 for game over, −260 for the player on the page of objects). They are interface: 0.02 to 0.03 units from the camera, depth test off.
- Main menu and options: ground and sky with a camera that only rolls, then the title, then the buttons from y = 0.018, pitch −512.

## Light and colour

- `CreateLight(azimuth, elevation, strength, ambient)`. Play: π/4, −π/4, 0.8, 0.2: light travels along (0.5, −0.71, 0.5), from the front left above. shade = max(0, −normal · light) + ambient.
- Menu title: 0.7 and 0.3 (small circling objects 0.5 and 0.2). Menu buttons: azimuth −π/4, 0.7 and 0.3.
- The field is not lit by this function. Its shades are fixed: tops 0.8, far walls 0.5, left walls 0.4, right walls 0.6, frame 0.8, name plate 0.7, floor 0.69 = (0.2 + 0.566) × 0.9.
- Shadows are a second drawing of the same surface with a darker shade: 0.5 on filled ground, 0.35 on the floor and for walls. The ball shadow uses the start value 0.345.
- `SetRGB` is white (255) during play. Fades change it from 0 to 255. Pause and game over turn the field blue or red, the game menu green, all through `SetRGB`.
- The darkness surprise sets `kPictureBrightness` to 0. Bonuses are drawn before the balls with full brightness on purpose (0x41880E), and so are mines, balls, glints, bursts, trail, chaser and digger:
  they glow in the dark; field, player and signs do not.
- No fog, no alpha test, no alpha blending. Blending is additive (one, one) and only used for glints, the shock wave, text, the level title and the circling objects of the menu.

## Order of a frame during play

| # | What | Page | Depth |
|---|---|---|---|
| 1 | border frame, tops of filled cells | 2 | always |
| 2 | shadows on the filled ground (y 0.008) | 2 | always |
| 3 | floor of the open cells | 0 | always |
| 4 | shadows on the floor (y 0) | 0 | test |
| 5 | moving background, screen border | 1 | always |
| 6 | shadows of the walls | 0 | test |
| 7 | far, left and right walls, tops of rising areas | 2 | test |
| 8 | name plate, counter panel | 3 | always |
| 9 | player, rising signs, bonuses, mines, balls | 3 | test |
| 10 | glints, additive | 3 | test |
| 11 | bursts, crumbs, trail, chaser, digger | 3 | test |
| 12 | ball shadows | 0 | test |

Three details matter for another renderer:

- **The floor is painted after the tops, without a depth test.** To make the hole look right, the cell edges of the floor are moved for every camera position: the program cuts the ray from the camera
  through the upper edge of the hole with the plane y = 0 (0x41E400). The floor quads therefore do not lie on the cell grid. Take the cells from `kFieldGrid` instead.
- The background ring is moved the same way, so that it starts exactly at the outer edge of the frame.
- The counter panel is drawn in the middle of the frame; it survives because its depth is 0.02.
- Walls are only made for the sides a camera from the front can see: far, left (columns 0 to 47) and right (columns 15 to 62). There are no near walls. A free camera would need its own geometry.
- Particles are drawn **without** blending: small solid squares with slightly dark corners.
- Field quads are merged along a row, up to 64 cells wide, and sent in blocks of 96 vertices.

## Texture pages

Pages 0 to 2 are 64 × 64 and repeated, page 3 is the atlas of 256 × 256.

| Page | Level | Menus |
|---|---|---|
| 0 | floor | ground |
| 1 | moving background | sky |
| 2 | filled ground, walls, frame | – |
| 3 | atlas | atlas |

Levels have no look of their own. Before each level `pick_level_textures` takes one of twelve sets of background, floor and filled ground, by lot among those used least. Menus have eight pairs of sky and ground.

Texture coordinates of the field: u = (x − 0.4) × 20, v = (z − 0.4) × 20, so one picture covers 16 × 16 cells. Walls use the lower quarter of the picture. The background moves by 0.0001 per ms along v.

Atlas during a level, in pixels:

| Region x, y, w, h | Content | Used by |
|---|---|---|
| 0, 0, 32, 32 | four quarters of ball colours: soft 1, hard 1 / soft 2, hard 2 (left column soft, right column hard) | balls |
| 32, 0, 32, 32 | colour swatches | see below |
| 64, 0, 192, 24 | digits, 16 wide, from x 80 | counters, level number |
| 0, 32 and 32, 32, each 32, 32 | exclamation mark, dollar sign | slow and score bonus |
| 64, 32 and 96, 32, each 32, 32 | heart, clock | counter panel |
| 128, 32, 64, 24; 192, 32, 24, 24; 216, 32, 24, 24 | "Level:", dollar (not used), percent | panel, level title |
| 240, 32, 16, 16 | white disc | particles; its centre is the texel of the glints |
| 0, 64, four × 64, 24 | +1000, +TIME, +LIFE, SLOW! | rising signs |
| 0, 88, 128, 24 | "Time is out" | rising sign 5 |
| 128, 88, 128, 24 | "Complete" | banner |
| 0, 112, 64, 24 | SPEED | rising sign 4 |
| 64, 112, 64, 24 | "Pause" | sign |
| 128, 112, 128, 24 | "Game over" | banner |
| 0, 136; 128, 136; 0, 160, each 128, 24; 64, 184, 128, 24 | quit, save, return, load | game menu |
| 0, 184, 64, 24 | "Game" | banner after the last level |
| 192, 160, 64, 64 | soft ring | shock wave |
| 0, 224, 256, 32 | relief with the word XONIX | name plate |

Swatches (32, 0), in atlas pixels: player body 32–40, 0–8 and 8–16, underside 40–48, 0–8; mine 48–56, 0–8, its spikes column 58; chaser body 48–56, 16–24, dome texel 33, 17;
digger body 48–56, 24–32, spikes column 63; trail post column 40–41, rows 8–16, burning column 46–47; logo 32–40, 24–32; lamps texel 62, 9; the clock and gauge bonuses single texels.
Objects of a single texel need their own material, a sharper picture does not help them.

Main menu atlas: buttons at x 128, y 0, 24, 48, 72, 120; options: y 64 to 136 at x 0 and y 96, 120 at x 128, "on" 128, 48 and "off" 168, 48 (40 × 24); letters A and R at 64, 0 and 64, 32;
brand picture at 128, 144 (128 × 64); characters from y 160 (small set) or y 96 (large set).

**Pictures are never cleared.** The heading "New Game" on the page "choice of the game" uses the button that the main menu left in the atlas (0x410838). A replacement atlas must follow the uploads in the same way.

The four translated Milka builds have a fifth page (4, 256 × 256) for the characters of the text screens, and a second level atlas for the end of a group, which holds a different word for "complete".

## Counter panel

Screen pixels for 640 × 480, scaled with the screen size and rounded down. Depth 0.02, no depth test. (code, run)

| Part | From 480 pixels width | Below |
|---|---|---|
| heart, lives | 0, 0, 32 × 32; digits at 32, 4 | 48 × 48; 48, 6 |
| time, clock | digits at 576, 4; picture at the right edge, 32 × 32 | 544, 6; 48 × 48 |
| "Level:", level | 0, 460, 64 × 20; digits at 64, 460 | 96 × 31; 96, 450 |
| percent sign, percent | 96, 460, 26 × 20; digits at 121, 460 | 144, 30 × 31; 174, 450 |
| score | six digits at 544, 460 | 496, 450 |
| digit | 16 × 20 | 24 × 30 |

- Lives, level and percent have two digits (one below 10 lives, three from 100 percent), time shows ms / 1024.
- The shown score follows the real one by 1 point per ms, the shown time by 32 ms per ms.
- Below 2 lives and below 10.24 s the digits blink in grey (brightness 128 to 255).
- On a wide screen everything can move to the real corners, because panel and field share no geometry.

## Draw catalogue

All 181 calls of `RenderObject` (135), `RenderSquares` (18), `ProcessBlk` (14), `ProcessParticular` (8) and `ProcessFon` (6). The address is the **return address** of the call, which the frame recorder stores as `caller`.
"Depth" test = less or equal, always = no test; depth is written in both cases. The column "surface" is a suggestion for the enhanced renderer, not original behaviour.
"Run" = the call was seen in recorded frames with exactly this page size, depth state and blend state (164 of 181). `ProcessFon` is not recorded as a scene call, so it has no entry there.

| Return address | What | Mesh | Page | Depth | Blend | Surface | Run |
|---|---|---|---|---|---|---|---|
| **ProcessBlk** | | | | | | | |
| 0x405337 | inner call of ProcessBlk | `0x4404C8` | 3 | test | add | (recorded by the outer call) | no |
| **High scores** | | | | | | | |
| 0x40F20B | moving backdrop | – | 1 | always | off | Sky, interface | no |
| 0x40F298 | score coin, right | `bonus_meshes[0]` | 3 | always | off | Metal, interface | yes |
| 0x40F2F4 | score coin, left | `bonus_meshes[0]` | 3 | always | off | Metal, interface | yes |
| 0x40F3E7 | falling mine, right | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x40F402 | falling mine, right | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x40F41D | falling mine, right | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x40F43A | rising mine, left | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x40F45B | rising mine, left | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x40F476 | rising mine, left | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x40F4CC | soft ball (only without name entry) | `ball_meshes[0]` | 3 | test | off | Skin, interface | yes |
| 0x40F4FA | hard ball (only without name entry) | `ball_meshes[2]` | 3 | test | off | Skin, interface | yes |
| **Information, rules** | | | | | | | |
| 0x40F7D9 | moving backdrop | – | 0 | always | off | Ground, interface | no |
| **Information, objects** | | | | | | | |
| 0x40FA3E | moving backdrop | – | 1 | always | off | Sky, interface | no |
| 0x40FAAC | hard ball | `ball_meshes[2]` | 3 | always | off | Skin, interface | yes |
| 0x40FADA | soft ball | `ball_meshes[0]` | 3 | always | off | Skin, interface | yes |
| 0x40FB34 | mine | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x40FB8D | score coin | `bonus_meshes[0]` | 3 | test | off | Metal, interface | yes |
| 0x40FBB9 | surprise | `bonus_meshes[5]` | 3 | test | off | Metal, interface | yes |
| 0x40FBE5 | slow-down disc | `bonus_meshes[3]` | 3 | test | off | Metal, interface | yes |
| 0x40FC3E | clock | `bonus_meshes[1]` | 3 | test | off | Metal, interface | yes |
| 0x40FC69 | speed gauge | `bonus_meshes[4]` | 3 | test | off | Metal, interface | yes |
| 0x40FCB0 | heart | `bonus_meshes[2]` | 3 | test | off | Metal, interface | yes |
| 0x40FD86 | player rotor | `player_rotor_mesh` | 3 | test | off | Metal, interface | yes |
| 0x40FD99 | player body | `player_body_mesh` | 3 | test | off | Metal, interface | yes |
| 0x40FDCF | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, interface | yes |
| 0x40FE06 | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, interface | yes |
| 0x40FE3D | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, interface | yes |
| 0x40FE73 | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, interface | yes |
| **Choice of the game** | | | | | | | |
| 0x410800 | moving backdrop | – | 0 | always | off | Ground, interface | no |
| 0x410838 | heading "New Game" | `menu_button_meshes[0]` | 3 | always | off | Stone, interface | yes |
| 0x4108BD | cursor ball, left | `ball_meshes[0]` | 3 | always | off | Skin, interface | yes |
| 0x4108D1 | cursor ball, right | `ball_meshes[0]` | 3 | always | off | Skin, interface | yes |
| 0x410959 | mine beside the heading | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| 0x410970 | mine beside the heading | `mine_mesh` | 3 | test | off | Creature, interface | yes |
| **Save game** | | | | | | | |
| 0x410CF1 | moving backdrop | – | 0 | always | off | Ground, interface | no |
| 0x410D81 | cursor ball | `ball_meshes[0]` | 3 | always | off | Skin, interface | no |
| **Load game** | | | | | | | |
| 0x411131 | moving backdrop | – | 0 | always | off | Ground, interface | no |
| 0x4111C1 | cursor ball | `ball_meshes[0]` | 3 | always | off | Skin, interface | no |
| **Menu background (main menu, options)** | | | | | | | |
| 0x411345 | ground plane | `0x53FB70` | 0 | always | off | Ground | yes |
| 0x411365 | sky | `0x53FD08` | 1 | always | off | Sky | yes |
| **Menu title (main menu, options)** | | | | | | | |
| 0x411576 | left X, first stroke | `logo_meshes[0]` | 3 | test | off | Metal, interface | yes |
| 0x4115A9 | right X, first stroke | `logo_meshes[0]` | 3 | test | off | Metal, interface | yes |
| 0x41161D | left X, second stroke | `logo_meshes[0]` | 3 | test | off | Metal, interface | yes |
| 0x411630 | right X, second stroke | `logo_meshes[0]` | 3 | test | off | Metal, interface | yes |
| 0x41165C | N, slanted stroke | `logo_meshes[0]` | 3 | test | off | Metal, interface | yes |
| 0x4116EB | O, ring | `logo_meshes[1]` | 3 | test | off | Metal, interface | yes |
| 0x41176C | N, left post | `logo_meshes[2]` | 3 | test | off | Metal, interface | yes |
| 0x411798 | N, right post | `logo_meshes[2]` | 3 | test | off | Metal, interface | yes |
| 0x411822 | I, post | `logo_meshes[3]` | 3 | test | off | Metal, interface | yes |
| 0x411948 | letter disc circling the I (A and R) | `logo_meshes[4]` | 3 | test | add | Glow, interface | yes |
| 0x411A25 | letter disc, opposite | `logo_meshes[4]` | 3 | test | add | Glow, interface | yes |
| 0x411ABF | hard ball inside the O | `ball_meshes[2]` | 3 | test | add | Glow, interface | yes |
| 0x411B7F | mine above the I | `mine_mesh` | 3 | test | add | Glow, interface | yes |
| 0x411C0C | mine circling below the title | `mine_mesh` | 3 | test | add | Glow, interface | yes |
| 0x411CAA | score coin circling below the title | `bonus_meshes[0]` | 3 | test | add | Glow, interface | yes |
| 0x411D00 | clock circling below the title | `bonus_meshes[1]` | 3 | test | add | Glow, interface | yes |
| 0x411D56 | slow-down disc circling below the title | `bonus_meshes[3]` | 3 | test | add | Glow, interface | yes |
| 0x411DD1 | heart circling below the title | `bonus_meshes[2]` | 3 | test | add | Glow, interface | yes |
| 0x411E3C | brand picture | `logo_meshes[6]` | 3 | test | off | Paper, interface | yes |
| **Main menu** | | | | | | | |
| 0x4123F3 | button "Exit" | `menu_button_meshes[5]` | 3 | test | off | Stone, interface | yes |
| 0x41242A | other four buttons | `menu_button_meshes[0..3]` | 3 | test | off | Stone, interface | yes |
| 0x412468 | cursor ball, left | `ball_meshes[0]` | 3 | test | off | Skin, interface | yes |
| 0x41247B | cursor ball, right | `ball_meshes[0]` | 3 | test | off | Skin, interface | yes |
| **Options** | | | | | | | |
| 0x412D37 | six buttons | `menu_button_meshes[6..11]` | 3 | test | off | Stone, interface | yes |
| 0x412D71 | sign "on" | `menu_button_meshes[12]` | 3 | test | off | Stone, interface | yes |
| 0x412D9A | sign "off" | `menu_button_meshes[13]` | 3 | test | off | Stone, interface | no |
| 0x412DEE | rail of a slider | `slider_rail_mesh` | 3 | test | off | Metal, interface | yes |
| 0x412ECB | handle of a slider, hard ball | `ball_meshes[3]` | 3 | test | off | Skin, interface | yes |
| 0x412EF5 | heading "Options" | `menu_button_meshes[1]` | 3 | test | off | Stone, interface | yes |
| 0x412F18 | cursor ball | `ball_meshes[0]` | 3 | test | off | Skin, interface | yes |
| **Digger** | | | | | | | |
| 0x4139D2 | crumbs of the digger | `digger_particles` | 3 | test | off | Particle | yes |
| 0x4139FC | digger body | `digger_body_mesh` | 3 | test | off | Creature | yes |
| 0x413ACD | digger spikes | `digger_spikes_mesh` | 3 | test | off | Creature | yes |
| **Chaser** | | | | | | | |
| 0x413C9B | chaser | `chaser_mesh` | 3 | test | off | Creature | yes |
| 0x413D2D | chaser dome | `chaser_dome_mesh` | 3 | test | off | Glow | yes |
| **Rising signs** | | | | | | | |
| 0x4140AE | rising sign of a bonus, 0 to 4 | `bonus_label_meshes` | 3 | test | off | Paper, interface | no |
| 0x41414F | rising sign "Time is out" | `bonus_label_meshes[5]` | 3 | test | off | Paper, interface | yes |
| **Bursts** | | | | | | | |
| 0x415B72 | burst of trail, mine or chaser, blocks of 120 | `burst_particles` | 3 | test | off | Particle, light in burst_colour | yes |
| 0x415BD3 | burst, last block | `burst_particles` | 3 | test | off | Particle, light in burst_colour | yes |
| **Broken cells** | | | | | | | |
| 0x415DE5 | crumbs of broken cells | `wall_particles` | 3 | test | off | Particle | yes |
| **Bonus bursts** | | | | | | | |
| 0x41660F | burst of a bonus | `bonus_particles` | 3 | test | off | Particle, light in its colour | yes |
| **Player wreck** | | | | | | | |
| 0x416759 | wreck of the player, green | `player_wreck_particles` | 3 | test | off | Particle | yes |
| 0x41679D | wreck of the player, red | `player_wreck_particles` | 3 | test | off | Particle | yes |
| 0x4167E1 | wreck of the player, white | `player_wreck_particles` | 3 | test | off | Particle | yes |
| **Play** | | | | | | | |
| 0x41883A | bonus score | `bonus_meshes[0]` | 3 | test | off | Metal | yes |
| 0x418866 | bonus time | `bonus_meshes[1]` | 3 | test | off | Metal | yes |
| 0x418892 | bonus life | `bonus_meshes[2]` | 3 | test | off | Metal | yes |
| 0x4188BE | bonus slow | `bonus_meshes[3]` | 3 | test | off | Metal | yes |
| 0x4188EA | bonus speed | `bonus_meshes[4]` | 3 | test | off | Metal | yes |
| 0x418916 | bonus surprise | `bonus_meshes[5]` | 3 | test | off | Metal | yes |
| 0x418949 | mines | `mine_mesh` | 3 | test | off | Creature | yes |
| 0x4189EA | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x418A5E | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x418A9C | glint on mines | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x418CCC | trail post, or its burning form | trail_post_mesh, burning_trail_post_mesh | 3 | test | off | Glow; burning: light | yes |
| **Level cleared** | | | | | | | |
| 0x41928E | banner "Complete" | `banner_meshes[0]` | 3 | always | off | Paper, interface | yes |
| 0x419343 | bonus | `bonus_meshes[kind]` | 3 | test | off | Metal | yes |
| 0x419384 | mines | `mine_mesh` | 3 | test | off | Creature | yes |
| 0x419412 | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x41948A | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x4194C8 | glint on mines | `blk_object` | 3 | test | add | Glow, no light | yes |
| **Last level of a group cleared** | | | | | | | |
| 0x419C7F | banner "Game" | `banner_meshes[5]` | 3 | always | off | Paper, interface | yes |
| 0x419C92 | banner "Complete" | `banner_meshes[0]` | 3 | always | off | Paper, interface | yes |
| 0x419D46 | bonus | `bonus_meshes[kind]` | 3 | test | off | Metal | yes |
| 0x419D86 | mines | `mine_mesh` | 3 | test | off | Creature | yes |
| 0x419E18 | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x419E8F | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x419ECD | glint on mines | `blk_object` | 3 | test | add | Glow, no light | yes |
| **Shock wave** | | | | | | | |
| 0x41A224 | shock wave | `shock_wave_vertices` | 3 | test | add | Glow, strong short light | yes |
| **Life lost, game over** | | | | | | | |
| 0x41AC33 | banner "Game over" | `banner_meshes[3]` | 3 | always | off | Paper, interface | yes |
| 0x41ACF6 | bonus | `bonus_meshes[kind]` | 3 | test | off | Metal | yes |
| 0x41AD36 | mines | `mine_mesh` | 3 | test | off | Creature | yes |
| 0x41ADD3 | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x41AE4B | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x41AE89 | glint on mines | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x41AEEC | torn-off rotor | `player_rotor_mesh` | 3 | test | off | Metal | yes |
| **Level start (the player comes down)** | | | | | | | |
| 0x41B452 | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x41B4C6 | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| **Level title** | | | | | | | |
| 0x41BA4C | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x41BAC0 | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x41BB65 | banner "Level" | `banner_meshes[1]` | 3 | always | add | Glow, interface | yes |
| 0x41BB9F | level number | BuildNumberObject | 3 | always | add | Glow, interface | yes |
| **Level title without blending** | | | | | | | |
| 0x41BDE2 | banner "Level" | `banner_meshes[1]` | 3 | always | off | Paper, interface | no |
| 0x41BE1C | level number | BuildNumberObject | 3 | always | off | Paper, interface | no |
| **Pause** | | | | | | | |
| 0x41C0C2 | banner "Pause" | `banner_meshes[2]` | 3 | always | off | Paper, interface | yes |
| 0x41C16F | bonus | `bonus_meshes[kind]` | 3 | test | off | Metal | yes |
| 0x41C1B0 | mines | `mine_mesh` | 3 | test | off | Creature | yes |
| 0x41C23E | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x41C2B6 | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x41C2F4 | glint on mines | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x41C39A | trail posts | `trail_post_mesh` | 3 | test | off | Glow | no |
| 0x41C3E0 | chaser | `chaser_mesh` | 3 | test | off | Creature | yes |
| 0x41C41A | chaser dome | `chaser_dome_mesh` | 3 | test | off | Glow | yes |
| 0x41C44E | digger body | `digger_body_mesh` | 3 | test | off | Creature | yes |
| 0x41C46C | digger spikes | `digger_spikes_mesh` | 3 | test | off | Creature | yes |
| **Game menu** | | | | | | | |
| 0x41C88D | "Quit game", chosen | `banner_meshes[4]` | 3 | always | off | Paper, interface | yes |
| 0x41C8B2 | "Save game" | `banner_meshes[6]` | 3 | always | off | Paper, interface | yes |
| 0x41C8F5 | "Load game", chosen | `banner_meshes[8]` | 3 | always | off | Paper, interface | yes |
| 0x41C924 | "Quit game" | `banner_meshes[4]` | 3 | always | off | Paper, interface | yes |
| 0x41C963 | "Save game", chosen | `banner_meshes[6]` | 3 | always | off | Paper, interface | yes |
| 0x41C98D | "Load game" | `banner_meshes[8]` | 3 | always | off | Paper, interface | yes |
| 0x41C9CB | "Return", chosen | `banner_meshes[7]` | 3 | always | off | Paper, interface | yes |
| 0x41C9F7 | "Return" | `banner_meshes[7]` | 3 | always | off | Paper, interface | yes |
| 0x41CAAD | bonus | `bonus_meshes[kind]` | 3 | test | off | Metal | yes |
| 0x41CAED | mines | `mine_mesh` | 3 | test | off | Creature | yes |
| 0x41CB7B | balls | `ball_meshes[kind]` | 3 | test | off | Skin | yes |
| 0x41CBF3 | glint on balls | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x41CC31 | glint on mines | `blk_object` | 3 | test | add | Glow, no light | yes |
| 0x41CCDB | trail posts | `trail_post_mesh` | 3 | test | off | Glow | no |
| 0x41CD21 | chaser | `chaser_mesh` | 3 | test | off | Creature | yes |
| 0x41CD5B | chaser dome | `chaser_dome_mesh` | 3 | test | off | Glow | yes |
| 0x41CD8F | digger body | `digger_body_mesh` | 3 | test | off | Creature | yes |
| 0x41CDAD | digger spikes | `digger_spikes_mesh` | 3 | test | off | Creature | yes |
| **Shadows** | | | | | | | |
| 0x41CF9E | shadow of mine, bonus, chaser, digger, player | `shadow_mesh` | 2, then 0 | always, then test | off | Shadow | yes |
| **Field** | | | | | | | |
| 0x41D271 | tops of rising cells, blocks of 96 vertices | `field_draw_vertices` | 2 | test | off | Stone | yes |
| 0x41D299 | tops of rising cells, rest | `field_draw_vertices` | 2 | test | off | Stone | yes |
| 0x41D459 | tops of filled cells, blocks of 96 vertices | `field_draw_vertices` | 2 | always | off | Stone | yes |
| 0x41D481 | tops of filled cells, rest | `field_draw_vertices` | 2 | always | off | Stone | yes |
| 0x41D642 | open floor, blocks of 96 vertices | `field_draw_vertices` | 0 | always | off | Ground | yes |
| 0x41D66E | open floor, rest | `field_draw_vertices` | 0 | always | off | Ground | yes |
| 0x41D843 | far walls, blocks of 96 vertices | `field_draw_vertices` | 2 | test | off | Stone | no |
| 0x41D86F | far walls, rest | `field_draw_vertices` | 2 | test | off | Stone | yes |
| 0x41D9DA | left walls, blocks of 96 vertices | `field_draw_vertices` | 2 | test | off | Stone | yes |
| 0x41DA06 | left walls, rest | `field_draw_vertices` | 2 | test | off | Stone | yes |
| 0x41DB6A | right walls, blocks of 96 vertices | `field_draw_vertices` | 2 | test | off | Stone | yes |
| 0x41DB96 | right walls, rest | `field_draw_vertices` | 2 | test | off | Stone | yes |
| 0x41DD13 | shadow of left walls, blocks of 96 vertices | `field_draw_vertices` | 0 | test | off | Shadow | yes |
| 0x41DD3F | shadow of left walls, rest | `field_draw_vertices` | 0 | test | off | Shadow | yes |
| 0x41DF30 | shadow of near walls, blocks of 96 vertices | `field_draw_vertices` | 0 | test | off | Shadow | no |
| 0x41DF5C | shadow of near walls, rest | `field_draw_vertices` | 0 | test | off | Shadow | yes |
| 0x41E682 | border frame of the field | `border_mesh` | 2 | always | off | Stone | yes |
| 0x41E6D6 | moving background, a ring around the field | `background_mesh` | 1 | always | off | Sky | yes |
| 0x41E767 | name plate in front of the field | `name_plate_vertices` | 3 | always | off | Metal | yes |
| **Player** | | | | | | | |
| 0x41EB2A | player rotor | `player_rotor_mesh` | 3 | test | off | Metal | yes |
| 0x41EB39 | player body | `player_body_mesh` | 3 | test | off | Metal | yes |
| 0x41EB72 | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, light | yes |
| 0x41EB98 | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, light | yes |
| 0x41EBBF | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, light | yes |
| 0x41EBE6 | player lamp | `player_lamp_mesh` | 3 | test | off | Glow, light | yes |
| **Ball shadow** | | | | | | | |
| 0x420C8D | shadow of a ball | `ball_shadow_mesh` | 0 | test | off | Shadow | yes |

Drawn without these calls: text (`TextShow`, page 3, additive, 40 × 15 characters), the counter panel (`ShowInfPanel`, called at 0x422342) and the screen border (`DrawScreenBorder`, twice).

Notes on the catalogue:

- A glint is made of seven triangles around the direction between light and camera; it samples one texel, brightness 1 in the middle and 0 at the rim. Radius 0.0055 for balls, 0.003 for mines. Only if the device can blend.
- `update_bonus_particles` also runs under the level title without blending; there the depth test is off.
- Shadows of one object are drawn twice, first on page 2 at the height of the filled ground, then on page 0 at the height of the floor. The first pass is painted over by the floor, the second hidden by the depth test.
- Digger shadows exist on the floor only.

## Verified and open

- Frames of eleven headless runs (six builds; menus, play, trail, death, game over, pause, game menu, cleared level, end of a group; chaser, digger and the end of a level were forced by writing to the original's memory)
  were compared with the catalogue: no unknown caller, no difference in page size, depth or blend state.
- Not seen in a run: 0x410D81, 0x4111C1 (saved-game cursors), 0x412D9A, 0x4140AE, 0x41BDE2, 0x41BE1C, 0x41C39A, 0x41CCDB, 0x41D843, 0x41DF30 and the calls that are not recorded (`ProcessFon`, the inner call of `ProcessBlk`). They are read from the code.
- Pictures were made by the reference rasteriser, not by a graphics card or by the original under Windows.
