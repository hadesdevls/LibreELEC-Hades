# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file), for the vertical pass of the luma of the enhancement layer
# (ccm_el_row_pairs()): one weight of the filter of the odd rows of annex B.3 one less. The composed luma must change.
FILE = 'src/renderer.c'
PAIRS = [
    ('111.0 * t[2] + 29.0 * t[3]', '110.0 * t[2] + 29.0 * t[3]'),
]
