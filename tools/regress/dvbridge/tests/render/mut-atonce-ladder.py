# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): the level that maps a picture before it is made larger
# not among those of the renderer.
PAIRS = [
    (' | (r && r->enlarges ? 0x2u : 0u)',
     ''),
]
