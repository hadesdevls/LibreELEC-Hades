# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): the places where the layer comes late stay where they are when the times of the stream move.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('        f->places[i].pts += zero - f->zero;\n',
     '        f->places[i].pts += 0;\n'),
]
