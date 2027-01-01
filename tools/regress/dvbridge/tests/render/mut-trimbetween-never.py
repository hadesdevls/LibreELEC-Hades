# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims, trimbetween_test) of tools/dvbridge/dvbridge_render.c: the trim made for the display is not drawn.
PAIRS = [
    ('    if (!t->trim.found && m->trims_between)\n',
     '    if (0)\n'),
]
