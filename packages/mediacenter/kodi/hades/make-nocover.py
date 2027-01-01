#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Draws nocover.png: the record that the music window of Estuary shows while a song with no cover
# plays, which the recipe of kodi puts in media (post_patch). It is the record of LibreELEC Hades
# (kodi-theme-Hades/shapes.py) on a card, at the pixels that a display of 4K gives to that place.
# The build does not run it. Usage: make-nocover.py <file to write>
import sys
from pathlib import Path

from PIL import Image

SIDE = 800
drawn = Path(__file__).resolve().parents[2] / "kodi-theme-Hades/overlay/media/hades"
card = Image.new("RGB", (SIDE, SIDE), (32, 35, 41))
for name, color, level, share in (("vinyl", (255, 255, 255), 0.75, 0.88), ("vinyl-label", (196, 200, 208), 0.62, 0.88)):
    side = round(SIDE * share)
    shape = Image.open(drawn / f"{name}.png").getchannel("A").resize((side, side), Image.LANCZOS)
    card.paste(color, ((SIDE - side) // 2,) * 2, shape.point(lambda value: round(value * level)))
card.save(sys.argv[1], optimize=True)
