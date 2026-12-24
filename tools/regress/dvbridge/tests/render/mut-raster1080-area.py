# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_metadata.h for the stage raster1080 (rg_edit): the active area of an output
# of 1920x1080 sent as that of the raster of 3840x2160.
PAIRS = [
    ('v[2 * i + 1] < d->beyond[i] ? v[2 * i + 1] : d->beyond[i];',
     '0;'),
]
