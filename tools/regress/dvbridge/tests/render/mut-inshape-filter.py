# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for the stage inshape (rg_edit): every picture made smaller with the
# filter of the user's option.
PAIRS = [
    ('    if (r->smaller)\n        params.downscaler',
     '    if (true)\n        params.downscaler'),
]
