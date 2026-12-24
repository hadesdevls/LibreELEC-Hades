# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_fine.c for hand_test.c (rg_edit): what is added next to black does not fade towards white: the curve goes past
# the maximum, or is flat before it.
PAIRS = [
    ('const double share = fmin(v / full, 1.0);', 'const double share = 0.0;'),
]
