# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_lut_glsl.c for hand_test.c (rg_edit): Kodi's own renderer takes the greys of a .cal
# for a table, whose cells are straight, and leaves its curve out.
PAIRS = [
    ('return lut->curve_alone || (lut->curve && lut->curve_only);', 'return lut->curve_alone;'),
]
