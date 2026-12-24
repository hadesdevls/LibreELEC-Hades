# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/pack_gles300.frag for the stage raster1080 (rg_edit): a raster of 1920x1080 turned
# over about the last row of 3840x2160.
PAIRS = [
    ('#define RASTER_LAST_ROW 1079',
     '#define RASTER_LAST_ROW 2159'),
]
