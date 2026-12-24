# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): a place is counted in packets as if the layer never came late.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    (' - f->rank.base_leading - f->rank.late;\n',
     ' - f->rank.base_leading;\n'),
]
