#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Makes look/eclipse.jpg, the eclipse of the black panels of the installer, with the function that draws the
# mark of the build (packages/mediacenter/kodi/brand/src/make-brand-images.py): the same light, larger.
#
#   make-eclipse.py --brand <make-brand-images.py> --jost <Jost .ttf> --out look/eclipse.jpg
#
# The size is that of the largest panel on a display at 200 %; the window makes it smaller for the others
# (Ui.Eclipse, which knows WIDTH, HEIGHT, the centre and RADIUS). Needs Python 3 with Pillow and NumPy.
import argparse
import hashlib
import importlib.util
import io
import types

import numpy as np
from PIL import Image

WIDTH, HEIGHT, CENTRE, RADIUS = 1560, 1250, (780, 505), 214


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--brand", required=True)
    p.add_argument("--jost", required=True)
    p.add_argument("--out", required=True)
    a = p.parse_args()
    spec = importlib.util.spec_from_file_location("brand", a.brand)
    brand = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(brand)
    brand.ARGS = types.SimpleNamespace(jost=a.jost)
    brand.RNG = np.random.default_rng(20261222)
    light = brand.mark(WIDTH, HEIGHT, CENTRE[0], CENTRE[1], RADIUS)
    out = io.BytesIO()
    Image.fromarray(brand.to8(light)).save(out, "JPEG", quality=90, subsampling=0, optimize=True)
    with open(a.out, "wb") as f:
        f.write(out.getvalue())
    print("%s %d bytes sha256 %s" % (a.out, len(out.getvalue()), hashlib.sha256(out.getvalue()).hexdigest()))


if __name__ == "__main__":
    main()
