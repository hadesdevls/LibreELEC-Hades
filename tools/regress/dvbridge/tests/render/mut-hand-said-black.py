# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_shape.c for hand_test.c (rg_edit): the curve that is said leaves out what the black of the display lifts.
PAIRS = [
    ('        if (black > 0.0f) {\n            /* (as the picture has it', '        if (black > 1.0f) {\n            /* (as the picture has it'),
]
