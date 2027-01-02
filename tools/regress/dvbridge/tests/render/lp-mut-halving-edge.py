# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for halving_test.c: the first column or row of a picture not read, the
# one beside it in its place.
FILE = 'src/renderer.c'
PAIRS = [
    ('"p.%c = clamp(2 * p.%c - 1 + "$", 0, %d);   \\n"', '"p.%c = clamp(2 * p.%c - 1 + "$", 1, %d);   \\n"'),
]
