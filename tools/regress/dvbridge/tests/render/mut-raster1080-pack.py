# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for the stage raster1080 (rg_edit): a frame packed for a raster
# that is not its own.
PAIRS = [
    ('    if (width != raster_w(r) || height != raster_h(r))\n        return false;\n',
     ''),
]
