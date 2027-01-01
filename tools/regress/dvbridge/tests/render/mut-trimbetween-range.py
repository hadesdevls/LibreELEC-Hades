# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims, trimbetween_test) of tools/dvbridge/dvbridge_placebo.c: read over the range of the first of its blocks and not of the display.
PAIRS = [
    ('    if (!dvbridge_trim_decode(&made, (unsigned)level, dvbridge_trim_pq12(peak), code))\n',
     '    if (!dvbridge_trim_decode(&made, (unsigned)level, made.between_pq[0], code))\n'),
]
