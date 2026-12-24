# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_shape.c for hand_test.c (rg_edit): a picture that is raised is taken for one that the display shows whole.
PAIRS = [
    ('!(params->target_gain > 1.0f) && ', ''),
]
