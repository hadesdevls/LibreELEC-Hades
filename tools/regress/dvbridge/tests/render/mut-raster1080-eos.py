# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_gl_pack.c for the stage raster1080 (rg_edit): the frame of black of
# 1920x1080 numbered as that of 3840x2160.
PAIRS = [
    ('    "#define RASTER_W 1920u\\n"',
     '    "#define RASTER_W 3840u\\n"'),
]
