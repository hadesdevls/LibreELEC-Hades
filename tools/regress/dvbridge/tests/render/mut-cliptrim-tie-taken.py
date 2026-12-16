# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: of two blocks of the nearest target, the first taken. cliptrim_test must fail it in the checks of two blocks of one target and no other.
PAIRS = [
    ('    if (unknown || below_twice || above_twice)\n',
     '    if (unknown)\n'),
]
