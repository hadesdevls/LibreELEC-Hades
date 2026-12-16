# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage brighter) of tools/dvbridge/dvbridge_render.c: the level 1 block of a scene taken up, and its pixels
# sent as they were (no curve for the transports). brighter_check.py must fail it in the pixels of every transport.
# mutant: the level 1 block taken up, the pixels as they were
PAIRS = [
    ('    if (r->low_latency || !dvbridge_brighter_curve(r->pending, pq))\n',
     '    if (true || r->low_latency || !dvbridge_brighter_curve(r->pending, pq))\n'),
]
