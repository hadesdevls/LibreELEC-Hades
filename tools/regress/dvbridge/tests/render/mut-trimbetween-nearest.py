# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims, trimbetween_test) of tools/dvbridge/dvbridge_placebo.c: the blocks taken whole, not by their distance.
PAIRS = [
    ('            sum[c] += weight[i] * ((double)code[c] - DVBRIDGE_TRIM_NEUTRAL);\n',
     '            sum[c] = (double)code[c] - DVBRIDGE_TRIM_NEUTRAL;\n'),
]
