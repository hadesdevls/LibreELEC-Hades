#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""shapes.py <overlay/media/hades>: draws the rounded shapes that every window of the skin is made of.

The build does not run it: the pictures are in the tree. White ones take their colour from the window.
r<radius>.png          a filled shape for buttons, rows and groups, border="<radius>"
whole.png              a circle that fills its square
pad.png, round.png     the same with an empty margin of 20, for the buttons that Estuary draws one over the other
ring.png               the outline of the picture that has the focus, border="28"
badge.png              the outline of a badge, such as 4K, border="12"
sheet.png              a panel with its hairline, border="34"
sheet-inset.png        the same with an empty margin of 40, for a panel that Kodi places by its picture, border="74"
shadow.png             the shadow below a panel or a card, border="96", 60 wider on each side
mask-*.png             the round corners of a picture, as its diffuse texture
mask-continue.png      the same for a film in progress, whose left goes into its card
over.png               the ground above the rows, once they move under the menu
fade.png               the darkness at the foot of the controls of the player
cardfade.png           the darkness below the year and the name on a card: both are read on a white picture
guide-veil.png         the darkness on the picture behind the guide: the left side and all below the words
bar.png                a thin line with round ends, border="5"
rail.png               the line of a slider, as high as its knob, border="13,0,13,0"
knob.png               the knob of a slider, which is seen on a dark row and on the light plate of the focus
knob-held.png          the same while the arrows move it
stripe.png             a line that stands, with round ends, for the kind of a programme, border="3"
now.png, now-down.png  the moment on the guide, border="4,48,20,20" and "156,4,20,20"
switch-*.png           the switch of a setting, also as it looks on the light plate of the focus"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

out = Path(sys.argv[1])


def edge(width, height, radius, inset=0.0):
    """How far inside a rounded rectangle the middle of each pixel is, in pixels (negative: outside)."""
    y, x = np.mgrid[0:height, 0:width] + 0.5
    dx = np.abs(x - width / 2) - (width / 2 - radius)
    dy = np.abs(y - height / 2) - (height / 2 - radius)
    far = np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0)
    return radius - far - inset


def cover(distance):
    return np.clip(distance + 0.5, 0, 1)


def save(name, alpha, colour=(255, 255, 255)):
    pixels = np.empty(alpha.shape + (4,), np.uint8)
    pixels[..., :3] = colour
    pixels[..., 3] = np.round(np.clip(alpha, 0, 1) * 255)
    Image.fromarray(pixels).save(out / name, optimize=True)


for radius in (14, 22, 28, 37, 40):
    side = radius * 2 + 8
    save(f"r{radius}.png", cover(edge(side, side, radius)))

side = 104
save("pad.png", np.pad(cover(edge(side - 40, side - 40, 30)), 20))
y, x = np.mgrid[0:240, 0:240] + 0.5
save("round.png", cover(80 - np.hypot(x - 120, y - 120)))
save("whole.png", cover(120 - np.hypot(x - 120, y - 120)))

side = 72
save("ring.png", cover(edge(side, side, 28)) * (1 - cover(edge(side, side, 24, 4))))

side = 28
save("badge.png", cover(edge(side, side, 10)) * (1 - cover(edge(side, side, 8.3, 1.7))))

side = 80
inside, line = cover(edge(side, side, 34)), 1 - cover(edge(side, side, 32.5, 1.5))
sheet = np.empty((side, side, 4), np.uint8)
light = (line * 0.09)[..., None]
sheet[..., :3] = np.round(np.array((21, 23, 28)) * (1 - light) + 255 * light)
sheet[..., 3] = np.round(inside * 255)  # (nothing of what is behind is read through it)
Image.fromarray(sheet).save(out / "sheet.png", optimize=True)
Image.fromarray(np.pad(sheet, ((40, 40), (40, 40), (0, 0)))).save(out / "sheet-inset.png", optimize=True)

side = 200
away = -edge(side, side, 94, 60)
save("shadow.png", 0.62 * np.exp(-np.square(np.clip(away + 12, 0, None) / 30)), (0, 0, 0))

for name, width, height, radius in (("wide", 760, 428, 40), ("poster", 520, 780, 40), ("square", 520, 520, 40),
                                    ("still", 1280, 720, 52), ("photo", 760, 507, 46), ("banner", 1704, 314, 44),
                                    ("swatch", 292, 112, 44), ("map", 864, 350, 12)):
    save(f"mask-{name}.png", cover(edge(width, height, radius)))

down = np.linspace(0, 1, 256)[:, None]
save("cardfade.png", np.repeat(0.86 * np.clip((down - 0.25) / 0.60, 0, 1) ** 1.2, 8, 1), (0, 0, 0))
save("fade.png", np.repeat(0.78 * np.clip((down - 0.42) / 0.58, 0, 1) ** 1.35, 8, 1), (0, 0, 0))
y = np.arange(230)[:, None] + 0.5
save("over.png", np.repeat(1 - np.clip((y - 150) / 80, 0, 1) ** 0.8, 8, 1))
# the picture of a film in progress: it comes out of the left, with round corners on the right
wide = cover(edge(1520 + 80, 732, 40))[:, 80:]
save("mask-continue.png", wide * np.clip((np.arange(1520)[None, :] + 0.5) / 420, 0, 1) ** 1.5)
save("bar.png", cover(edge(16, 10, 5)))
save("rail.png", np.pad(cover(edge(26, 8, 4)), ((10, 10), (1, 1))))
for name, face in (("knob", (255, 255, 255)), ("knob-held", (255, 222, 179))):
    alpha, inside = cover(edge(28, 28, 14)), cover(edge(28, 28, 10, 4))[..., None]
    pixels = np.empty((28, 28, 4), np.uint8)
    pixels[..., :3] = np.round(np.array((11, 11, 13)) * (1 - inside) + np.array(face) * inside)
    pixels[..., 3] = np.round(alpha * 255)
    Image.fromarray(pixels).save(out / f"{name}.png", optimize=True)
save("stripe.png", cover(edge(6, 16, 3)))
# a key has its own room around it: the rows of the keyboard have none between them
save("key-face.png", np.pad(cover(edge(56, 56, 18)), 4))


side_y, side_x = np.mgrid[0:270, 0:480]
left = 0.9 * np.clip(1 - (side_x + 0.5) / 480 / 0.78, 0, 1) ** 0.9
below = np.clip(((side_y + 0.5) / 270 - 0.12) / 0.26, 0, 1)
below = 0.94 * below * below * (3 - 2 * below)
save("guide-veil.png", 1 - (1 - left) * (1 - below) * 0.86, (3, 4, 6))


def moment(width, height, across, along):
    """A dot with a line below it."""
    y, x = np.mgrid[0:height, 0:width] + 0.5
    line = 0.7 * np.clip(2 - np.abs(x - across), 0, 1) * (y > along)
    return np.maximum(line, cover(9 - np.hypot(x - across, y - along)))


save("now.png", moment(44, 84, 34, 36))
save("now-down.png", moment(44, 190, 34, 146).T)

for name, back, knob, left in (("on", (255, 222, 179, 255), (11, 11, 13), 33), ("off", (255, 255, 255, 56), (255, 255, 255), 5),
                               ("on-focus", (11, 11, 13, 255), (255, 255, 255), 33),
                               ("off-focus", (11, 11, 13, 70), (255, 255, 255), 5)):
    big = 2
    # 20 of nothing on its right: Kodi leaves 8 there, and the rows 28
    track = np.pad(cover(edge(68 * big, 40 * big, 20 * big)), ((0, 0), (0, 20 * big)))
    y, x = np.mgrid[0:40 * big, 0:88 * big] + 0.5
    dot = cover(15 * big - np.hypot(x - (left + 15) * big, y - 20 * big))
    a = track * back[3] / 255
    pixels = np.empty(track.shape + (4,), np.uint8)
    alpha = dot + a * (1 - dot)
    for i in range(3):
        pixels[..., i] = np.round((knob[i] * dot + back[i] * a * (1 - dot)) / np.maximum(alpha, 1e-6))
    pixels[..., 3] = np.round(alpha * 255)
    Image.fromarray(pixels).save(out / f"switch-{name}.png", optimize=True)
