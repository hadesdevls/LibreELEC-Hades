# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_shape.c for hand_test.c (rg_edit): the midtones move twice as much, and the curve falls on its way up.
PAIRS = [
    ('#define MIDTONES_MOST 0.8', '#define MIDTONES_MOST 1.6'),
]
