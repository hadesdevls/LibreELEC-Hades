# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_shape.c for hand_test.c (rg_edit): a curve that was drawn for a brighter display is cut at the peak of this one.
PAIRS = [
    ('rolled_off(fmin(through_points(s, x), fmax(drawn, peak)), POINTS_KNEE * peak, drawn, peak)', 'fmin(through_points(s, x), peak)'),
]
