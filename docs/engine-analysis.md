# The engine inside AirXonix

AirXonix 1.37 contains AxySoft's engine as statically linked code at 0x401000-0x40E6EF; the game follows up to 0x42291F, then come Microsoft's D3DX library and the C runtime. In AxySoft's later games the same engine is a separate DLL with exported names. Those names (`RenderObject`, `SndPlay`, `ProtonStart` ...) are used here, the names of everything else are ours. All addresses are for the reference build (Milka, English); every function, variable and structure is in [`docs/data/airxonix-1.37-symbols.json`](data/airxonix-1.37-symbols.json), see [symbols.md](symbols.md).

This page gives the overview. Details are in [rendering-analysis.md](rendering-analysis.md), [directx-analysis.md](directx-analysis.md), [audio-analysis.md](audio-analysis.md), [input-analysis.md](input-analysis.md), [timing-analysis.md](timing-analysis.md) and [resource-formats.md](resource-formats.md).

## Start-up

`ProtonStart` (0x407020) is WinMain and holds the whole life of the program:

1. Throws away some random numbers depending on the clock, opens the log file, writes version, time and machine information to it (`LogSystemInformation`).
2. Initialises D3DX and lists the Direct3D devices with their 16-bit modes in 4:3, 240 to 1600 pixels wide (`EnumerateDevices`): at most 10 devices with 32 modes each.
3. Reads `setup.bin`, 0x398 bytes, structure `SetupFile`; `DefaultSettings` if it is missing. Devices are found again by a checksum of their name, modes by their width.
4. Shows a warning if there is no hardware device, then the main dialog (`MainDialogProc`) with the settings dialog behind it. The settings are saved before the game starts.
5. Creates the window, takes 4 MB of static memory, maps the sound bank and builds the picture index.
6. Creates the D3DX context at 16 bits per pixel. If that fails it tries other depth buffers and at last 640x480.
7. Creates vertex buffer, render states, four texture pages and four upload surfaces.
8. Starts DirectSound and the sound thread, looks for joysticks and calls `run_game_program` (0x422360), which returns when the player leaves.
9. Releases everything in reverse order. A fatal error ends in a message box.

## Frame

There is no main loop in the engine. Each screen of the game has its own loop:

    RenderBegin -> game draws -> RenderEnd -> game moves by GetMiddleDTM() milliseconds

- `RenderBegin` handles the window messages, restores the device after a change of program and opens the scene. With 0 the frame is not drawn.
- `RenderEnd` closes the scene, calls `FrameClock` and `MusicFadeStep` and shows the picture. On a software device the picture is copied from an own target to the back buffer first.
- `FrameClock` waits in a busy loop until 6 ms have passed since the last frame, so there are never more than about 166 pictures per second.
- `GetMiddleDTM` is the mean of the last four frame times, at most 100 ms. The game moves everything by this number, so its steps depend on the frame rate.

## Models

The builder (`NewStaticObject`, `AddSphere`, `AddSpinSurface`, `AddFlatFigure` ...) collects up to 512 vertices and 512 polygons in global tables. `ConstructOutput` copies them into a `ModelObject`: model vertices, turned vertices, a drawable `LitMesh` and the polygon list. A polygon has four corners as byte offsets into 44-byte vertices; the value 3 as fourth corner marks a triangle.

`TransformObject` applies a matrix (nine floats and a scale) and lights in one step. `RotateObjectX/Y/Z` and `RotateObjectByMatrix` only turn, and `LightObject` must follow. A full turn has 2048 steps for matrices and the camera, but `RotateObject...` takes radians.

The light is one direction and a base value (`CreateLight`): shade = max(0, -normal . light) + base, per vertex.

## Renderer

Direct3D only gets finished screen vertices (`ScreenVertex`, 32 bytes). `RenderObject` and `RenderSquares` do the rest on the processor:

1. Move the vertices into view space (x right, y down, z forward) and compute the distance to the four side planes of the view.
2. Drop polygons that lie outside one plane, clip those that cross one. There is no near plane.
3. Project. The horizontal opening is 90 degrees. The depth written is the linear distance.
4. Drop polygons that show their back, by the sign of their area on the screen.
5. Write colour = shade x `SetRGB` colour x picture brightness and draw with one indexed call.

Culling, clipping and lighting of Direct3D are off. Blending is always additive (both factors one) and only used when the device can do it and high quality is on.

Other drawing functions: `RenderSquares` for quadrilaterals, `ProcessParticular` for particles as squares towards the viewer, `ProcessFon` for a picture behind everything, `ProcessBlk` for the bright spot on balls, `DrawScreenBorder` for a dark frame that hides open edges.

Textures are four pages. `LoadTextureImages` pastes pictures from the resource into a 16-bit surface (5-6-5) in system memory, `UploadTextures` copies all pages with their mipmaps to video memory.

## Text and counters

Text is a grid of 40 x 15 cells. A cell is one number: character in the top byte, colour below. `TextPrint` fills cells, `TextShow` draws the whole grid with one call and a brightness from 0 to 31. The characters lie in 6 rows of 16 on a texture page.

Counters over the game (`AddInfCounter`) are numbers with a fixed count of digits, at most 32 digits together; panel pictures (`AddInfPicture`) are fixed pictures, at most 64. `ShowInfPanel` draws both in front of everything.

## Sound

The sound thread mixes everything itself into 22050 Hz, 8 bits, stereo.

- The mixing ring holds 32-bit sums. A one-shot sound is added completely ahead of the read position and cannot be stopped afterwards.
- Seven loops and the music are added piece by piece on each turn of the thread.
- A table with 96 volume steps for each sample value replaces multiplication; step 64 is the original loudness, sounds use at most step 85.
- `ClampToOutput` limits the sums and writes the samples to the output buffer.
- Mode 1 writes to the primary buffer, mode 2 to a secondary buffer of 64 KB, mode 0 is silent.
- Sounds in space get their volumes from the distance and two ear directions (`PositionToVolumes`).
- Music is a mapped file, played in a loop. `PlayMusic` fades the old track out before the new one starts.

## Input

The window procedure keeps a table of 288 key states and two queues of eight entries, for keys and for characters. `AxJoyWork` turns both joysticks into keys above 0x100: 0x100-0x103 directions and 0x104-0x10D buttons of the first, 0x10E-0x117 buttons and 0x118-0x11B directions of the second. Two mouse queues exist, but nothing reads them.

A timer of 500 ms puts the pointer onto its own position, which keeps the screen saver away.

## Resources and memory

- Pictures lie in a resource of the EXE, a list of records with tag and size; the index has room for 128.
- Sounds lie in `music/29.mus`. A resource with tags and lengths tells where each one starts. Music files hold nothing but samples.
- `GetStaticMemory` hands out pieces of the 4 MB block, rounded up to 32 bytes. There is no check for its end and nothing is given back, so models are built once.
- `SetFpuSinglePrecision` sets the x87 unit to 24-bit precision. Results of the original can differ from the same formula in double precision.

## What is not certain

Names that end in `_maybe` are a guess. The registration check (0x413170) was recognised by its place in the start-up and left alone.
