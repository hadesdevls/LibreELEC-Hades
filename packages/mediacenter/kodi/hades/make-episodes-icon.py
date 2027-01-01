#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Draws episodes.png, next to this script: the icon of the button of the video OSD of Estuary that
# shows the other episodes of the series that plays (the window hadesepisodes), which the recipe of
# kodi copies into the skin (post_patch), as it does discmenu.png and scopes.png. Drawn for this
# build, in the manner of make-discmenu-icon.py (the same stroke); nothing of it is taken from
# Estuary or any other source. Usage: make-episodes-icon.py <file to write>
# A video with two more behind it, 128x128, 8-bit grey + alpha like the other OSD button textures,
# antialiased by 8x8 supersampling. Standard library only.
import struct
import sys
import zlib

W = H = 128
S = 8  # supersampling factor per axis


def covered(x, y):
    # the frame of the video, with round corners (stroke 8 px, as discmenu.png)
    dx, dy = max(abs(x - 64) - 32, 0), max(abs(y - 80) - 16, 0)
    if 8 <= (dx * dx + dy * dy) ** 0.5 <= 16:
        return True
    # the triangle in it
    if 56 <= x <= 76 and abs(y - 80) <= (76 - x) * 0.6:
        return True
    # and the edges of the two behind it, with round ends
    for middle, half in ((38, 30), (20, 20)):
        end = max(abs(x - 64) - half, 0)
        if (end * end + (y - middle) ** 2) ** 0.5 <= 4:
            return True
    return False


rows = []
for py in range(H):
    row = bytearray([0])  # filter type 0
    for px in range(W):
        hits = 0
        for sy in range(S):
            for sx in range(S):
                if covered(px + (sx + 0.5) / S, py + (sy + 0.5) / S):
                    hits += 1
        alpha = round(255 * hits / (S * S))
        row += bytes([255, alpha])  # white glyph, coverage as alpha
    rows.append(bytes(row))


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)


png = b'\x89PNG\r\n\x1a\n'
png += chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 4, 0, 0, 0))
png += chunk(b'IDAT', zlib.compress(b''.join(rows), 9))
png += chunk(b'IEND', b'')
open(sys.argv[1], 'wb').write(png)
print(f'{sys.argv[1]}: {len(png)} bytes')
