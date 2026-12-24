# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for mmr_shapes_test.c: what the digits of the coefficients have too
# much taken away for the terms of the first order alone, whatever the orders of the component
FILE = 'src/renderer.c'
PAIRS = [('ci * 8, mmrt, mmrt, mmrt, nq - 1, nq - 1, nq - 1);', 'ci * 8, mmrt, mmrt, mmrt, 0, 0, 0);')]
