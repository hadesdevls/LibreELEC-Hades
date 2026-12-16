# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the farthest block above the target looked for instead of the nearest. cliptrim_test must fail it in the checks of the nearest of several blocks above and no other.
PAIRS = [
    ('        } else if (!above || target + 1 < above_target) {\n',
     '        } else if (!above || target > above_target + 1) {\n'),
]
