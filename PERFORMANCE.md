# Performance

Measured on 24 December 2026 with a release build at commit `e57f35f`. Machine: Ryzen 7 5700X3D, 64 GB, **GeForce GTX 1080 Ti** (2017, driver
580.196.11), CachyOS, KDE Plasma on Wayland. Scene: "Hard", played by the program itself. The specification's target machine (Radeon RX
7900 XTX) was not available.

## Frames per second in a window, 1920 x 1080, no limit

Private desktop (`scripts/headless.sh`), Vulkan, 5 seconds each, game and pictures running together.

| Preset | Average fps | 1 % low | 0.1 % low | Frame ms, median | Frame ms, 99th percentile |
|---|---|---|---|---|---|
| Classic | 6 455 | 1 216 | 495 | 0.14 | 0.29 |
| Enhanced Medium | 537 | 253 | 97 | 1.85 | 2.65 |
| Enhanced High | 374 | 199 | 98 | 2.64 | 4.17 |
| Enhanced Ultra | 243 | 130 | 107 | 4.07 | 7.22 |
| Ray Tracing High | 190 | 125 | 103 | 5.29 | 6.83 |

## GPU time per picture, average ms

Vulkan, off-screen, from timestamp queries.

| Preset | 1280 x 800 | 1920 x 1080 | 2560 x 1440 | Video memory at 1440p, MiB |
|---|---|---|---|---|
| Classic | 0.04 | 0.07 | 0.10 | 218 |
| Steam Deck | 0.96 | 1.68 | 2.67 | 514 |
| Enhanced Low | 0.48 | 0.81 | 1.34 | 388 |
| Enhanced Medium | 1.04 | 1.77 | 2.85 | 519 |
| Enhanced High | 1.63 | 2.79 | 4.30 | 728 |
| Enhanced Ultra | 2.60 | 4.02 | 6.26 | 1 257 |
| Ray Tracing High | 3.11 | 5.84 | 9.04 | 681 |
| Ray Tracing Ultra | 5.21 | 9.07 | 15.48 | 1 118 |

OpenGL, Enhanced High, 1920 x 1080: 3.08 ms. This card has no ray tracing units; ray tracing runs on its general cores.

## Where the time goes: Enhanced High, 1920 x 1080, ms

| Pass | ms | Pass | ms |
|---|---|---|---|
| Shading | 0.81 | Shadow maps | 0.13 |
| Sun visibility, soft and contact shadows | 0.47 | Resolve, history | 0.16 |
| Ambient occlusion | 0.30 | Bloom, tone mapping | 0.13 |
| Mirrored views and planes | 0.21 | Presentation, interface | 0.07 |
| Depth and normals | 0.18 | Reflections | 0.13 |

## Against the specification's budgets

| Target | Budget | Here | |
|---|---|---|---|
| 3840 x 2160, 240 Hz, High | 4.17 ms | 5.72 ms, one single picture | not reached on this card. The target is stated for a card several times as fast: **unverified** |
| 3840 x 2160, 120 Hz, ray tracing | 8.33 ms | not measured | **unverified** |
| 2560 x 1440, 144 Hz, High | 6.94 ms | 4.30 ms | reached |
| 1280 x 800, 90 Hz, Steam Deck preset | 11.1 ms | 0.96 ms on this card | on a Steam Deck: **unverified** |

Dynamic resolution (`graphics.dynamic_resolution`) lowers the scale of the scene, never of the interface, when a picture takes longer than
`graphics.target_frame_ms`.

## Simulation

Measured while this program still ran the original: about 0.5 ms per step of 8 ms without pictures (1 900 steps per second including the pilot
that plays it). The native game needs about the same: 1 881 steps per second including the pilot, on a busy machine (`--benchmark-simulation`). A step costs the same in every
preset, because the game does not know about them.

## Measuring

```sh
airxonix-native --benchmark 5 --preset enhanced-high                         # in a window
airxonix-native --benchmark 5 --headless --resolution 1920x1080              # GPU times only: see below
airxonix-native --benchmark-simulation
```

Off-screen, every picture is accumulated until it stands still, up to 32 times. Its GPU times are those of one picture, but its frame rate means
nothing. History of the renderer's own changes: `docs/performance-budgets.md`.
