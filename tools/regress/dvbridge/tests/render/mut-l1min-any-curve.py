# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage l1min) of tools/dvbridge/dvbridge_placebo.c: the response to the minimum given to every mapping to SDR
# (libplacebo's spline, SMPTE ST 2094-10 and the automatic curve at 100 cd/m2 too, mapped as BT.2390 with it).
# l1min_test must fail it in the checks "same-sdr100-spline-*", "same-sdr100-st2094-*" and "same-sdr100-auto-*" and no
# other.
PAIRS = [
    ('    if (sdr && level1 && params->tone_mapping_function == &pl_tone_map_bt2390) {\n',
     '    if (sdr && level1) {\n'),
]
