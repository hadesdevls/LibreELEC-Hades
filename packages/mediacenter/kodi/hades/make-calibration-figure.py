#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Draws cal_ratio.png, next to this script: the figure of the video calibration window that is
# stretched until it is as wide as it is high. The recipe of kodi puts it in the place of
# Estuary's own (post_patch), which has the logo of Kodi in its middle; the skin Hades takes it from
# there. Drawn for this build; nothing of it is taken from Estuary or any other source.
# Usage: make-calibration-figure.py <file to write>
# The square frame is where Estuary's is (462 wide, 21 thick, in a picture of 500), as the window
# counts on. Inside is the mark of Hades: a ring, thicker towards its point of light at the upper
# right. A circle shows a wrong pixel ratio sooner than a square does. White, 500x500, 8-bit grey +
# alpha, antialiased by 8x8 supersampling. Standard library only.
import struct
import sys
import zlib

W = H = 500
S = 8  # supersampling factor per axis

FRAME = (19, 40, 460, 481)  # outer edge, inner edge, inner edge, outer edge
CENTRE = 250.0
OUTER = 150.0  # radius of the ring
INNER = 136.0  # radius of the disc before it, moved away from the light by SHIFT on each axis
SHIFT = 5.0
LIGHT = CENTRE + 143.0 * 0.5 ** 0.5, CENTRE - 143.0 * 0.5 ** 0.5
POINT = 17.0  # radius of the point of light


def mark(x, y):
    dx, dy = x - CENTRE, y - CENTRE
    if dx * dx + dy * dy <= OUTER * OUTER:
        ix, iy = dx + SHIFT, dy - SHIFT
        if ix * ix + iy * iy > INNER * INNER:
            return True
    lx, ly = x - LIGHT[0], y - LIGHT[1]
    return lx * lx + ly * ly <= POINT * POINT


STEPS = [(i + 0.5) / S for i in range(S)]
rows = []
for py in range(H):
    row = bytearray([0])  # filter type 0
    for px in range(W):
        if FRAME[0] <= px < FRAME[3] and FRAME[0] <= py < FRAME[3]:
            if not (FRAME[1] <= px < FRAME[2] and FRAME[1] <= py < FRAME[2]):
                alpha = 255
            elif 85 <= px < 415 and 85 <= py < 415:
                alpha = round(255 * sum(mark(px + a, py + b) for a in STEPS for b in STEPS) / (S * S))
            else:
                alpha = 0
        else:
            alpha = 0
        row += bytes([255, alpha])  # white, the coverage as alpha
    rows.append(bytes(row))


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)


png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 4, 0, 0, 0)) \
    + chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) + chunk(b'IEND', b'')
with open(sys.argv[1], 'wb') as f:
    f.write(png)
