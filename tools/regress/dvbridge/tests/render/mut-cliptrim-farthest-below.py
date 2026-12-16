# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the farthest block below the target looked for instead of the nearest. cliptrim_test must fail it in the checks of the nearest of several blocks below and no other.
PAIRS = [
    ('            if (!below || target > below_target + 1) {\n',
     '            if (!below || target + 1 < below_target) {\n'),
]
