# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): what the random-access pictures of the two layers say is not looked at.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('        if (f->alike.run >= LATE_KEYS && f->alike.varied) {\n',
     '        if (false) {\n'),
]
