# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): the threshold of the dither of the pixel
# beside, not that of the copy.
PAIRS = [
    ('texelFetch(dvbridge_noise, ivec2(gl_FragCoord.xy) & 63, 0)',
     'texelFetch(dvbridge_noise, (ivec2(gl_FragCoord.xy) + 1) & 63, 0)'),
]

