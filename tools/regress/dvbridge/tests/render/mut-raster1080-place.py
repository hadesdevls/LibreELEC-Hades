# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_core.c for the stage raster1080 (rg_edit): a picture placed beyond the
# raster of 1920x1080 taken.
PAIRS = [
    ('    if (context->beyond[0] && (',
     '    if (false && ('),
]
