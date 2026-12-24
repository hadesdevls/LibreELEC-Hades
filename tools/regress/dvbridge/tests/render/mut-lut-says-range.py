# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_lut.c for lut3d_test.c (rg_edit): a .cube that says its range is read with the one
# of the caller. The one that Hades makes of a matrix must then be found in video levels where the setting says so.
PAIRS = [
    ("says_full ? (struct dvbridge_lut_range){0.0f, 255.0f} : range;", "range;"),
]
