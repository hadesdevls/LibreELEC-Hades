# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for mmr_shapes_test.c: the array of the coefficients of a component
# with one MMR piece of order 1 has one element, which is declared as a vector, and the shader does not build
FILE = 'src/renderer.c'
PAIRS = [('n = PL_MAX(ch->num_pieces * nq, 2);', 'n = ch->num_pieces * nq;')]
