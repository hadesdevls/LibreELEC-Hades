# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims, trimbetween_test) of tools/dvbridge/dvbridge_render.c: a trim made whether or not the setting asks for it.
PAIRS = [
    ('    if (!t->trim.found && m->trims_between)\n',
     '    if (!t->trim.found)\n'),
]
