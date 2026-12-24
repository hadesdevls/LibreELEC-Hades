# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for the stage inshape (rg_edit): a part of a picture drawn as if
# it began with its first sample.
PAIRS = [
    ('    at[0] -= (int)v[0];\n    at[1] -= (int)v[1];\n',
     ''),
]
