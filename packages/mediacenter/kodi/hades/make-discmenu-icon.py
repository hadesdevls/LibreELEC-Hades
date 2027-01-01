#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Draws discmenu.png, next to this script: the icon of the button of the video OSD of Estuary that
# opens the main menu of a disc whose film has a pop-up menu too (the action DiscTopMenu), which the
# recipe of kodi copies into the skin (post_patch), as it does commentary.png and scopes.png. Drawn
# for this build, in the manner of make-commentary-icon.py (the same stroke); nothing of it is taken
# from Estuary or any other source. Usage: make-discmenu-icon.py <file to write>
# A white disc with its hole, 128x128, 8-bit grey + alpha like the other OSD button textures,
# antialiased by 8x8 supersampling. Standard library only.
import struct
import sys
import zlib

W = H = 128
S = 8  # supersampling factor per axis


def covered(x, y):
    # the edge of the disc, its hole, and the light on it (stroke 8 px, as commentary.png)
    dx, dy = x - 64, y - 64
    r = (dx * dx + dy * dy) ** 0.5
    if 40 <= r <= 48 or 9 <= r <= 17:
        return True
    return 24 <= r <= 32 and dx > 0 > dy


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
