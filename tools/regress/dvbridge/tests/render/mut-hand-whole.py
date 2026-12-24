# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_shape.c for hand_test.c (rg_edit): a scene that the display shows whole is left to libplacebo, which draws no
# curve for it: the shape does nothing there.
PAIRS = [
    ('(!params->inverse_tone_mapping && !(params->target_gain > 1.0f) && brightest < past);', 'false;'),
]
