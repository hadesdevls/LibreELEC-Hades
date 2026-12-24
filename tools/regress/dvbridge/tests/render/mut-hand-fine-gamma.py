# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_fine.c for hand_test.c (rg_edit): a higher gamma makes the midtones brighter.
PAIRS = [
    ('(gamma + (double)fine->gamma) / gamma', '(gamma - (double)fine->gamma) / gamma'),
]
