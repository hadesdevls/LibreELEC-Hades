# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_guimask.h (rg_edit): the rows of the tile mask of the GUI texture taken from the
# raster's top as the texture has them, where the composite of native Dolby Vision draws the texture's last row at the
# raster's top. What the GUI draws at the top of the screen is looked for at its bottom: stage p5cover must fail.
PAIRS = [
    ('    const int y0 = height - t1, y1 = height - t0;', '    const int y0 = t0, y1 = t1;'),
]
