# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: two codes of the peak for each code of the clip trim. cliptrim_test must fail it in the checks of the clip taken and no other.
PAIRS = [
    ('        add += weight[i] * ((double)code - DVBRIDGE_TRIM_NEUTRAL) / 4095.0;\n',
     '        add += weight[i] * ((double)code - DVBRIDGE_TRIM_NEUTRAL) / 2047.5;\n'),
]
