# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for lut3d_test.c (rg_edit): to compare, the middle of the output and not that
# of the place of the picture. A picture in a place of its own must then have more of it without the LUT than its half.
PAIRS = [
    ("target.crop.x0 + 0.5f * (target.crop.x1 - target.crop.x0) : 0.0f;", "0.5f * (float)width : 0.0f;"),
]
