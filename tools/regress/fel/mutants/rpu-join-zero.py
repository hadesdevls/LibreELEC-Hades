# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module: after a join, the time that stood for 0 before it is one picture's.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('    if (f->zero_twice)\n        f->zero_before = f->zero;\n',
     ''),
]
