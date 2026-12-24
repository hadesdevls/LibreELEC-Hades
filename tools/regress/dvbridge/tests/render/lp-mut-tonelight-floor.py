# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for tonelight_test.c: the least that a color is divided by left as it was
# with the curve in PQ, where a light of 1 is 10000 nits: far too much for the table in light, in units of 2^-40 of its peak
FILE = 'src/shaders/colorspace.c'
PAIRS = [('${const float: 1e-9f * unit}', '${const float: 1e-9f}')]
