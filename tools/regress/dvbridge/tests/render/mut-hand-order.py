# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_lut.h for hand_test.c (rg_edit): the table of greys goes before the 3D LUT.
PAIRS = [
    ('    DVBRIDGE_LUT_PART_FILE = 2,\n    DVBRIDGE_LUT_PART_GREYS = 3,\n', '    DVBRIDGE_LUT_PART_GREYS = 2,\n    DVBRIDGE_LUT_PART_FILE = 3,\n'),
]
