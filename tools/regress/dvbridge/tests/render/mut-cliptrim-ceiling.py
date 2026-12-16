# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the peak moved past 4095. cliptrim_test must fail it in the check of a scene near 4095 and no other.
PAIRS = [
    ('    level1->clip = (float)(add < room ? add : room);\n',
     '    level1->clip = (float)add;\n'),
]
