# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for halving_test.c: the rows of a picture halved both ways taken one higher.
FILE = 'src/renderer.c'
PAIRS = [
    ('SH_FLOAT(hv->weights[t]), id, t - 1, img->h - 1);',
     'SH_FLOAT(hv->weights[t]), id, t - 2, img->h - 1);'),
]
