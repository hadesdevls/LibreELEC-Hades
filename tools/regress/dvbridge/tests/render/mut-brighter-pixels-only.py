# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage brighter) of tools/dvbridge/dvbridge_metadata.h: a scene taken up in its pixels goes with the level 1
# block of the video as mastered, so that the display is told a brightest below that of the picture. brighter_check.py
# must fail it in the level 1 block of every transport.
# mutant: the pixels taken up, the level 1 block as mastered
PAIRS = [
    ('            if (raised)\n                memcpy(v, bright_l1, sizeof(bright_l1));\n', ''),
]
