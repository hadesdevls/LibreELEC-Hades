# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for halving_test.c: the four samples of a pixel taken a tenth of one aside by
# the filter that weighs them.
FILE = 'src/renderer.c'
PAIRS = [
    ('pl_filter_sample(&cfg, i - 1.5);',
     'pl_filter_sample(&cfg, i - 1.4);'),
]
