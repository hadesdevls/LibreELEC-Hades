# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): the picture that a frame with something over it
# is drawn into let go while that frame is in it.
PAIRS = [
    ('    if (!r || (r->ready && !r->packed))\n        return 0;\n    size_t bytes = 0;\n',
     '    if (!r)\n        return 0;\n    size_t bytes = 0;\n'),
]
