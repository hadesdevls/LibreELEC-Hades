# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the shares of the blend swapped between the block below and the block above. cliptrim_test must fail it in the checks of the clip of a blend and no other.
PAIRS = [
    ('        weight[0] = (u - t) / (u - b);\n',
     '        weight[0] = (t - b) / (u - b);\n'),
    ('        weight[1] = (t - b) / (u - b);\n',
     '        weight[1] = (u - t) / (u - b);\n'),
]
