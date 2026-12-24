# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/pack_gles300.frag for the stage raster1080 (rg_edit): the GUI of 1920x1080 read as
# that of 3840x2160.
PAIRS = [
    ('#define RASTER_SIZE_X 1920.0\n#define RASTER_SIZE_Y 1080.0',
     '#define RASTER_SIZE_X 3840.0\n#define RASTER_SIZE_Y 2160.0'),
]
