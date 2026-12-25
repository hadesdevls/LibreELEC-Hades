# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage headroom) of tools/dvbridge/dvbridge_render.c: what is above white and below black is not put beside
# the picture: cut, as before 3.0.1. headroom_test.c must fail it (grey).
PAIRS = [
    ('    if (h->scaled != h->beside)\n        return true;\n',
     '    if (h)\n        return true;\n'),
]
