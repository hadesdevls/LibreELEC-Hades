# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_gl_pack.c for atonce_test.c (rg_edit): the black around a picture put into another
# area is that of full range.
PAIRS = [
    ('    if (put)\n        form = *put;\n',
     '    if (put) {\n        form = *put;\n        form.range = 0;\n    }\n'),
]

