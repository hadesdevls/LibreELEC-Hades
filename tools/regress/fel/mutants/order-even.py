# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): random-access pictures that are all as far from each other are taken for proof.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('        if (f->alike.run >= LATE_KEYS && f->alike.varied) {\n',
     '        if (f->alike.run >= LATE_KEYS) {\n'),
]
