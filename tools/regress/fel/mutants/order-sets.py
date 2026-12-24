# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module: an access unit is looked at for a picture again before the parameter sets of the layer came.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('        if (!f->timed && own_sets &&\n',
     '        if (!f->timed && (own_sets || true) &&\n'),
]
