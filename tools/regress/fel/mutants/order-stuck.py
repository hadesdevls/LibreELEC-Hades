# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): ... and are never taken for it, however often they are found.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('                if (++f->late_common < 2)\n',
     '                if (true)\n'),
]
