# Steam Deck

**Never run on a Steam Deck: UNVERIFIED.** What exists is prepared from the device's published data (1280×800, 40 to 90 Hz, RDNA 2 with 8 compute
units, 4 cores, Vulkan with ray query).

- Preset `steam-deck`: Enhanced picture at low to medium settings, no ray tracing, at most 60 pictures per second, dynamic resolution. Exact values:
  `src/app/settings.cpp`, `Settings::apply`.
- First start: the import wizard works with buttons and with a finger. Files are chosen in a window with large rows that also lists memory
  cards and external drives.
- Launcher: a finger scrolls every page and list; a tap presses. All pages fit 1280×800 in English, German and Turkish.
- Controls in the game: `controller-support.md`. On the touch screen, the side nearest to the finger is the direction; the upper left corner is
  Escape.
- Typing the name of a profile or a high score needs the on-screen keyboard (Steam + X).
- Losing the focus or going to the background pauses the simulation and releases all keys. Afterwards the game goes on from the same step.

What was checked instead of a device: the launcher's tests run offscreen at 1280×800 and include scrolling with a finger and the controller
functions (`tests/launcher/test_ui.cpp`), and pictures of every page at that size were looked at.

To verify on a device: import a disc image from a memory card in Game Mode, start the game, play one level, suspend and resume, read frame time and
power with the performance overlay, run `--self-test`.
