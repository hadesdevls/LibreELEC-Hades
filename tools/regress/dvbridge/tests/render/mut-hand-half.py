# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_lut.c for hand_test.c (rg_edit): the comparison leaves out the colour of the film too.
PAIRS = [
    ('if (split && !kept && p != DVBRIDGE_LUT_PART_COLOUR) {', 'if (split && !kept) {'),
]
