# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_colour.c for hand_test.c (rg_edit): the hue turns the other way for one of the two axes of ICtCp in the shader
# alone. The picture is then not the one that is worked out.
PAIRS = [
    ('highp float t2 = 2.0 * (t * co - p * si);', 'highp float t2 = 2.0 * (t * co + p * si);'),
]
