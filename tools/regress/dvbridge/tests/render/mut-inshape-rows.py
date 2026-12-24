# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for the stage inshape (rg_edit): the rows composed of a film that
# was moved are those of where it was.
PAIRS = [
    ('        params.active_rows[0] = (int)margins[2] - at[1];\n        params.active_rows[1] = 2160 - (int)margins[3] - at[1];\n',
     '        params.active_rows[0] = (int)margins[2];\n        params.active_rows[1] = 2160 - (int)margins[3];\n'),
]
