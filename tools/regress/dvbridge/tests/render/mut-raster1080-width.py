# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/pack_gles300.frag for the stage raster1080 (rg_edit): the rows of 1920x1080 numbered
# as those of 3840x2160.
PAIRS = [
    ('#define RASTER_W 1920u',
     '#define RASTER_W 3840u'),
]
