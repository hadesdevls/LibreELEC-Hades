# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: of a blend, the last block with a code taken alone. cliptrim_test must fail it in the checks of codes in both blocks of a blend and no other.
PAIRS = [
    ('        add += weight[i] * ((double)code - DVBRIDGE_TRIM_NEUTRAL) / 4095.0;\n',
     '        if (code != DVBRIDGE_TRIM_NEUTRAL)\n            add = weight[i] * ((double)code - DVBRIDGE_TRIM_NEUTRAL) / 4095.0;\n'),
]
