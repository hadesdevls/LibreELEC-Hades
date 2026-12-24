# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for the stage inshape (rg_edit): a picture whose bars fall outside
# the raster is refused.
PAIRS = [
    ('    return (x >= 0 && y >= 0 && x <= 3840 - width && y <= 2160 - height) ||\n',
     '    return (x >= 0 && y >= 0 && x <= 3840 - width && y <= 2160 - height) || (false &&\n'),
    ('            2160 - (int)margins[3] <= y + height);\n}\n\n/* the rows were made',
     '            2160 - (int)margins[3] <= y + height));\n}\n\n/* the rows were made'),
]
