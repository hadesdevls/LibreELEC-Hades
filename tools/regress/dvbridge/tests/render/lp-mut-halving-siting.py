# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for halving_test.c: the chroma of a picture at the top left read as if it were
# in the middle.
FILE = 'src/renderer.c'
PAIRS = [
    ('+ 0.25 - shift[hv->axis] / 2.0 - 0.5;',
     '+ 0.25 - 0.5;'),
]
