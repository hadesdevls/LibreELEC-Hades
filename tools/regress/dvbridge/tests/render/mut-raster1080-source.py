# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for the stage raster1080 (rg_edit): the source transport, of
# 3840x2160, not told that the output is 1920x1080.
PAIRS = [
    ('    if (r->raster_1080)\n        r->source_why',
     '    if (false)\n        r->source_why'),
]
