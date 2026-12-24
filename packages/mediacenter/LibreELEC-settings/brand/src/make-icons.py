#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""make-icons.py <folder>: draws the icons of the settings of the system (service.libreelec.settings).

White on nothing, 120 x 120 with a stroke of 6: the hand of the icons of the skin LibreELEC Hades
(packages/mediacenter/kodi-theme-Hades/icons.py), which gives the ones that are not here. The window gives them their
colour. The build does not run it: the pictures are in the tree, in the folder media next to this one.

net-<type>.png  the type of a connection as ConnMan names it
bt-<icon>.png   the kind of a Bluetooth device as BlueZ names it; bt.png for any other, and for the notices of Bluetooth
unlock.png      an open network
down.png        the arrow at the ends of the bar of a long list, for the mouse: small, with room to click around it

Needs Python 3 with Pillow.
"""
import math
import pathlib
import sys

from PIL import Image, ImageDraw

SIDE, UP, STROKE = 120, 8, 6
out = pathlib.Path(sys.argv[1])


class Icon:
    def __init__(self):
        self.image = Image.new("L", (SIDE * UP, SIDE * UP), 0)
        self.draw = ImageDraw.Draw(self.image)

    def dot(self, x, y, radius):
        self.draw.ellipse([(x - radius) * UP, (y - radius) * UP, (x + radius) * UP, (y + radius) * UP], fill=255)
        return self

    def line(self, *points, closed=False):
        path = list(points) + ([points[0]] if closed else [])
        for (x1, y1), (x2, y2) in zip(path, path[1:]):
            self.draw.line([x1 * UP, y1 * UP, x2 * UP, y2 * UP], fill=255, width=STROKE * UP)
        for x, y in path:
            self.dot(x, y, STROKE / 2)
        return self

    def arc(self, x, y, rx, start, end, ry=None):
        """clockwise from `start` to `end` degrees; 0 is at three o'clock"""
        ry = ry or rx
        steps = max(8, round(abs(end - start) / 2))
        return self.line(*((x + rx * math.cos(math.radians(start + (end - start) * i / steps)),
                            y + ry * math.sin(math.radians(start + (end - start) * i / steps)))
                           for i in range(steps + 1)))

    def ring(self, x, y, radius):
        return self.arc(x, y, radius, 0, 360)

    def box(self, x1, y1, x2, y2, r):
        self.line((x1 + r, y1), (x2 - r, y1)).line((x1 + r, y2), (x2 - r, y2))
        self.line((x1, y1 + r), (x1, y2 - r)).line((x2, y1 + r), (x2, y2 - r))
        for x, y, start in ((x1 + r, y1 + r, 180), (x2 - r, y1 + r, 270), (x2 - r, y2 - r, 0), (x1 + r, y2 - r, 90)):
            self.arc(x, y, r, start, start + 90)
        return self

    def save(self, name):
        alpha = self.image.resize((SIDE, SIDE), Image.LANCZOS)
        white = Image.new("L", (SIDE, SIDE), 255)
        Image.merge("RGBA", (white, white, white, alpha)).save(out / f"{name}.png", optimize=True)


# the connections: a socket for a cable, the waves of a Wi-Fi network, and a shield with the way in
Icon().box(12, 16, 108, 104, 12).line((36, 80), (36, 54), (48, 54), (48, 42), (72, 42), (72, 54), (84, 54), (84, 80), closed=True) \
    .save("net-ethernet")
Icon().dot(60, 92, 7).arc(60, 92, 26, 225, 315).arc(60, 92, 48, 225, 315).arc(60, 92, 70, 225, 315).save("net-wifi")
Icon().line((60, 12), (102, 27), (102, 58), (94, 80), (80, 96), (60, 108), (40, 96), (26, 80), (18, 58), (18, 27), closed=True) \
    .ring(60, 50, 10).line((60, 60), (60, 78)).save("net-vpn")
Icon().box(26, 54, 94, 106, 10).arc(60, 40, 24, 180, 345, 28).line((36, 40), (36, 54)).dot(60, 80, 7).save("unlock")
Icon().line((35, 48), (60, 73), (85, 48)).save("down")

# the Bluetooth devices
Icon().line((34, 38), (84, 82), (60, 106), (60, 14), (84, 38), (34, 82)).save("bt")
Icon().box(12, 68, 108, 106, 12).dot(34, 87, 5).dot(52, 87, 5).line((84, 68), (84, 38)).arc(84, 38, 15, 205, 335) \
    .arc(84, 38, 29, 215, 325).save("bt-modem")
Icon().line((14, 46), (34, 46), (58, 24), (58, 96), (34, 74), (14, 74), closed=True).arc(58, 60, 24, -45, 45) \
    .arc(58, 60, 44, -45, 45).save("bt-audio-card")
Icon().arc(60, 56, 44, 180, 360).line((16, 56), (16, 70)).line((104, 56), (104, 70)).box(12, 62, 32, 94, 8) \
    .box(88, 62, 108, 94, 8).line((98, 94), (98, 98)).arc(86, 98, 12, 0, 90).line((86, 110), (68, 110)).dot(64, 110, 6) \
    .save("bt-audio-headset")
Icon().line((22, 34), (38, 34), (46, 20), (74, 20), (82, 34), (98, 34)).line((10, 46), (10, 88)).line((110, 46), (110, 88)) \
    .line((22, 100), (98, 100)).arc(22, 46, 12, 180, 270).arc(98, 46, 12, 270, 360).arc(98, 88, 12, 0, 90) \
    .arc(22, 88, 12, 90, 180).ring(60, 66, 19).save("bt-camera-photo")
Icon().box(34, 8, 86, 112, 12).line((53, 98), (67, 98)).save("bt-phone")
Icon().box(10, 32, 78, 88, 12).line((78, 54), (110, 38), (110, 82), (78, 66)).save("bt-camera-video")
Icon().box(32, 10, 88, 110, 28).line((60, 30), (60, 48)).save("bt-input-mouse")
keyboard = Icon().box(8, 28, 112, 92, 12).line((42, 74), (78, 74))
for row, first in ((46, 28), (60, 28)):
    for key in range(5):
        keyboard.dot(first + 16 * key, row, 4)
keyboard.save("bt-input-keyboard")
Icon().line((74, 26), (22, 26)).arc(22, 38, 12, 270, 180).line((10, 38), (10, 88)).arc(22, 88, 12, 180, 90) \
    .line((22, 100), (98, 100)).arc(98, 88, 12, 90, 0).line((110, 88), (110, 62)) \
    .line((58, 74), (62, 58), (98, 22), (110, 34), (74, 70), closed=True).save("bt-input-tablet")
Icon().line((32, 42), (32, 14), (88, 14), (88, 42)).line((32, 84), (22, 84)).arc(22, 74, 10, 90, 180).line((12, 74), (12, 52)) \
    .arc(22, 52, 10, 180, 270).line((22, 42), (98, 42)).arc(98, 52, 10, 270, 360).line((108, 52), (108, 74)) \
    .arc(98, 74, 10, 0, 90).line((98, 84), (88, 84)).line((32, 68), (88, 68), (88, 106), (32, 106), closed=True) \
    .save("bt-printer")
Icon().box(10, 18, 110, 88, 10).line((44, 104), (76, 104)).save("bt-computer")
