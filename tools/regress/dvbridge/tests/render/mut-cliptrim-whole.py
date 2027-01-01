# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the nearest block below taken whole where no block is above. cliptrim_test must fail it in the checks of a block below the target and no other.
PAIRS = [
    ('        weight[0] = over ? 1.0 : (s - t) / (s - b);\n',
     '        weight[0] = 1.0;\n'),
]
