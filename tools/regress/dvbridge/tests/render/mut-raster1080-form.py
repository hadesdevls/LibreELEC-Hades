# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_metadata.h for the stage raster1080 (rg_edit): the offsets of the RPU sent as
# they are at 1920x1080 too.
PAIRS = [
    ('DVBRIDGE_DV_L5_AS_GIVEN && !d->beyond[0]) {',
     'DVBRIDGE_DV_L5_AS_GIVEN) {'),
]
