# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for p5gui_test.c, mode sent (rg_edit): the matrix of the metadata taken for
# one that gives R'G'B' of BT.2020, where it gives the signal of the DM header.
PAIRS = [
    ('        sent->affine = tp->affine;\n', '        sent->affine = 1;\n'),
]
