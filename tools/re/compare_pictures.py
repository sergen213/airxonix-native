#!/usr/bin/env python3
"""Compares pictures of the original (reference_log.c, .bmp) with native ones of the same step (airxonix-reference-replay --pictures, .ppm).

compare_pictures.py <folder with bmp> [folder with ppm] [--sheet <folder>]      one folder: both lie side by side, as reference-suite.sh leaves them

For each picture found in both: mean difference of the colour channels (0-255), share of pixels off by more than 32, mean colour
difference (native minus original), and the shift of the native picture, in steps of a quarter pixel, at which the difference is
smallest. The outermost three pixels are left out. --sheet writes original, native and four times the difference side by side.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def load(path):
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float32)


def shifted(a, dx, dy):
    """The picture moved right by dx and down by dy, between -1 and 1, linear in between."""
    for axis, d in ((1, dx), (0, dy)):
        if d:
            a = a * (1 - abs(d)) + np.roll(a, 1 if d > 0 else -1, axis=axis) * abs(d)
    return a


def difference(a, b):
    return np.abs(a - b)[3:-3, 3:-3]


def main():
    args = [a for a in sys.argv[1:] if a != "--sheet"]
    sheet = Path(args.pop()) if "--sheet" in sys.argv else None
    if len(args) not in (1, 2):
        sys.exit(__doc__)
    print(f"{'picture':16} {'mean':>6} {'>32':>7} {'native - original':>22}   best shift {'mean':>6} {'>32':>7}")
    steps = [i / 4 for i in range(-4, 5)]
    for original in sorted(Path(args[0]).rglob("*.bmp")):
        native = original.with_suffix(".ppm") if len(args) == 1 else Path(args[1]) / (original.stem + ".ppm")
        if not native.exists():
            continue
        a, b = load(original), load(native)
        if a.shape != b.shape:
            print(f"{original.stem:16} sizes differ: {a.shape} {b.shape}")
            continue
        d = difference(a, b)
        colour = (b - a)[3:-3, 3:-3].mean(axis=(0, 1))
        best = min(((difference(a, shifted(b, x, y)).mean(), x, y) for x in steps for y in steps))
        e = difference(a, shifted(b, best[1], best[2]))
        far = lambda m: 100 * (m.max(axis=2) > 32).mean()
        print(f"{original.stem:16} {d.mean():6.2f} {far(d):6.2f}% {colour[0]:7.2f}{colour[1]:7.2f}{colour[2]:7.2f}   {best[1]:+.2f} {best[2]:+.2f}  {e.mean():6.2f} {far(e):6.2f}%")
        if sheet:
            sheet.mkdir(parents=True, exist_ok=True)
            out = np.concatenate([a, b, np.clip(np.abs(a - b) * 4, 0, 255)], axis=1).astype(np.uint8)
            Image.fromarray(out).save(sheet / (original.stem + ".png"))


main()
