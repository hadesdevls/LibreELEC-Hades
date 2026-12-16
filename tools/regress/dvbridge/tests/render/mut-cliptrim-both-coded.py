# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: a blend with codes in both blocks taken. cliptrim_test must fail it in the check of codes in both blocks of a blend and no other.
PAIRS = [
    ('    if (coded > 1)\n        return;\n',
     '    if (coded > 2)\n        return;\n'),
]
