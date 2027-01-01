# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the source's peak not compared with the targets. cliptrim_test must fail it in the checks of a source no brighter than the display or than the block above and no other.
PAIRS = [
    ('    if (below && above) {\n        if (!(u < s || (trims && u == s)))\n            return 0;\n',
     '    if (below && above) {\n'),
    ('        if (!(t < s || over))\n            return 0;\n',
     ''),
    ('    if (above) {\n        if (!(u < s || (trims && u == s)))\n            return 0;\n',
     '    if (above) {\n'),
]
