# DirectX and Windows interfaces

AirXonix 1.37. Engine and game are one program with fixed addresses. All six builds import exactly the same 130 functions (read from the import tables), so one runtime serves all. That runtime is now the development-only reference; the native game uses neither DirectX nor any replacement for it.

| Library | Functions | Used for | Provided by |
|---|---|---|---|
| DDRAW | `DirectDrawCreateEx`, `DirectDrawEnumerateExA` | DirectDraw 7: mode list, flip chain, textures; Direct3D 7 behind it | `win32/ddraw7.cpp`; draws are recorded, not rasterised in the call |
| DSOUND | ordinal 1 (`DirectSoundCreate`) | one stereo buffer; mixing and 3D panning are done by the engine | `win32/dsound.cpp` |
| WINMM | `joyGetNumDevs`, `joyGetDevCapsA`, `joyGetPosEx` | two joysticks | `win32/misc.cpp` |
| USER32 | 43 | window, messages (keyboard), two dialogs | `win32/user32.cpp` |
| GDI32 | 5 | dialogs | `win32` |
| KERNEL32 | 73 | files, resources, clock, the sound thread | `win32` |
| ADVAPI32 | open, query | start-up log | `win32` |
| SHELL32 | `ShellExecuteA` | links | `win32` |

Not used: DirectInput, DirectMusic, DirectShow, DirectSound3D, MIDI, the Windows timer functions. D3DX 7 is linked in and runs as original code.
Addresses of the runtime's functions are found through the import table; the four translated builds only have one table entry in another place.

## Device

- Full screen, 16-bit colour (565), 16-bit depth, one back buffer, sizes 4 : 3 from 240 to 1 600 pixels width. Fallbacks: other depth buffer, 640 × 480, defaults.
- One vertex buffer for 1 024 vertices of format 0x1C4: `{x, y, z, rhw, diffuse, specular, u, v}`, 32 bytes, already transformed. Index lists come from system memory. Triangle lists only.
- Transformation, lighting, back-face removal and clipping run on the processor. Direct3D receives screen positions.
- z is the distance from the camera itself, `rhw` its reciprocal. Everything visible is nearer than 1. The depth buffer is cleared to 0.999.
- Four textures (five in the translated Milka builds): 64 × 64 three times, 256 × 256; three mip levels requested, format 565. The first three have half the size with "high-quality textures" off (0x405340).

## Render states

Set once at 0x405770 and again after a lost device:

| State | Value |
|---|---|
| shading | Gouraud |
| perspective correction, dithering | on |
| specular, lighting, clipping by Direct3D | off |
| back-face removal by Direct3D | none |
| depth test | on, less or equal |
| depth write | on (default, never changed) |
| texture stage 0 | modulate; magnify, minify and mip filter value 2 |
| blending | one + one, off; only set if the device can do it |

Only three things change while drawing: the texture (`SetTexture`, 0x4056B0), the depth function (`SetZFunc`, 0x4056E0: 1 = less or equal, 0 = always) and additive blending on or off (`SetBlend`, 0x405720).
Each remembers the last value and does nothing if it is the same. Without blending support `SetBlend` has no effect at all, and the game leaves out glints and moving menu backgrounds and shows the level title on black.

Not used: fog, alpha test, alpha blending, colour key, materials, Direct3D lights, stencil, several texture stages, own texture address modes (repeat is the default and is needed), index buffers.

## Consequences

- A renderer needs one vertex format, one blend mode and three depth settings: off, test, always with write.
- World positions are lost in these triangles. The native engine therefore describes every object also before the transformation (`src/engine/canvas.h`), and the reference records the calls of the scene functions (`proton/proton.cpp`); `rendering-analysis.md` lists all of them.
- The original has depth bits to spare only near the camera. Shadows lie 0.0009 and wall shadows 0.0005 above the floor; a depth buffer with other spacing must keep these gaps apart.
- Lost surfaces are handled by waiting 300 ms and restoring twice in `RenderBegin` (0x405C50). The reference never loses surfaces, and the native game has none.

Read from the machine code and seen in frames recorded by our runtime. The original was not run on a graphics card for this document.
