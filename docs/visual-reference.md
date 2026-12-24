# Pictures: the original against the native Classic picture

**"Native" means here the original program in our Linux runtime**, now the development-only reference. The rewritten game gives that reference's Classic picture triangle by triangle
(`port-status.md`), so the numbers hold for it as well, except for the dark border at the edge, which it does not draw.

Pictures of the same step from the original under Wine and from the native version, 640 x 480. Because the state is equal bit for bit (`reference-baseline.md`),
objects, camera and light are the same, and every difference comes from drawing. The outermost three pixels are left out.

**Result:** nothing is displaced. The colours differ by 2 to 3 of 255 levels on average, almost completely because the original draws in 16-bit colour.

## Reference rasteriser against the original

Mean difference of the colour channels, share of pixels off by more than 32, mean of native minus original for red, green, blue.

| Picture | Mean | > 32 | Colour shift |
|---|---|---|---|
| Main menu | 2.58 | 0.09 % | +1.8 +1.0 +1.1 |
| Level 1, start | 2.23 | 0.01 % | +1.6 +1.3 +2.8 |
| Level 1, playing | 2.15 | 0.02 % | +2.0 +1.0 +2.7 |
| Trail on fire | 2.24 | 0.01 % | +1.9 +1.0 +2.8 |
| Life lost, shock wave and particles | 2.71 | 0.15 % | +2.4 +1.6 +3.1 |
| Level 1, later | 2.40 | 0.03 % | +1.1 +1.3 +3.0 |
| Hard balls, broken cells, mine, bonus | 2.23 | 0.04 % | +0.9 +1.4 +3.1 |
| Chaser and digger | 2.41 | 0.04 % | +1.5 +1.3 +2.9 |
| Bonuses in the picture | 2.32 | 0.04 % | +1.6 +1.3 +2.8 |
| Game over | 2.41 | 0.22 % | +2.0 +1.5 +2.8 |
| Choice of a saved game | 2.64 | 0.00 % | +3.5 +1.5 +2.6 |
| Level 1, cleared | 2.43 | 0.04 % | +0.9 +1.5 +3.1 |
| Title of level 2 | 2.54 | 0.03 % | +2.8 +1.4 +2.4 |

**Geometry.** The native picture was moved by -1 to +1 pixel in both directions in steps of a quarter. The difference is smallest without any shift in all
thirteen pictures. The half pixel by which the sibling project was off is not there.

**Colour.** The original's picture has 32 levels of blue. When the native picture is cut to 5, 6 and 5 bits, the mean difference falls from

| Picture | 24 bit | cut to 16 bit |
|---|---|---|
| Level 1, start | 2.23 | 0.36 |
| Main menu | 2.58 | 0.75 |
| Hard balls | 2.23 | 0.16 |
| Chaser and digger | 2.41 | 0.51 |

So the native picture is not brighter by intention; it keeps what the original cuts off. Wine draws without dithering although the program switches it on. A
graphics card of 2001 may have dithered (UNVERIFIED).

**What is left** after that are single pixels at edges and in particles.

## Renderers with the graphics card

Main menu at step 100, Classic, against the same two pictures:

| Renderer | against the original | against the reference rasteriser |
|---|---|---|
| Vulkan | 3.16, 0.51 % > 32 | 1.51, 0.41 % |
| OpenGL | 3.16, 0.51 % > 32 | 1.51, 0.41 % |

Vulkan and OpenGL agree with each other in these numbers. The other pictures were compared only with the reference rasteriser; for the renderers against the
rasteriser see the renderer tests.

## Repeating it

`scripts/reference-suite.sh` leaves the original (`.bmp`) and the native picture (`.ppm`) of each step in `.local/reference/<schedule>/`. Then:

```
tools/re/compare_pictures.py .local/reference --sheet .local/reference/sheets
```

The sheets show original, native and four times the difference side by side. They are pictures of the game and stay in `.local`.

## Not covered

Enhanced mode (it is meant to look different), wide view (the original has none), resolutions above 640 x 480, options, high scores, information pages, real
Windows.
