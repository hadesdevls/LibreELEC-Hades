#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""unlit.py <overlay/media/hades> [--check]: the landscape of the theme Eclipse OLED, meridian-black.png, out of meridian.png.

The build does not run it: the picture is in the tree. What is nearly black in the landscape is black in it, so that an OLED
does not light it; from there the light comes back little by little, and what is lit is as it was, with its hue."""
from pathlib import Path
import sys

import numpy as np
from PIL import Image

BLACK = 12  # of 255: the brightest colour of a point that is left unlit


def unlit(picture):
    points = np.asarray(picture.convert("RGB")).astype(np.float64)
    brightest = points.max(axis=2, keepdims=True)
    # (smooth from BLACK to three times that: no edge is seen where the light begins)
    back = np.clip((brightest - BLACK) / (2 * BLACK), 0, 1)
    return Image.fromarray(np.round(points * back * back * (3 - 2 * back)).astype(np.uint8))


def main(folder, check):
    made, path = unlit(Image.open(folder / "meridian.png")), folder / "meridian-black.png"
    if not check:
        made.save(path, optimize=True)
        return 0
    if path.is_file() and np.array_equal(np.asarray(Image.open(path).convert("RGB")), np.asarray(made)):
        return 0
    print("meridian-black.png is not the one that is made now")
    return 1


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1]), "--check" in sys.argv))
