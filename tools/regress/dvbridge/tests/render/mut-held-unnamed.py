# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for stereo3d_repeat_test.c (rg_edit): the picture's name left out of the
# key. A view is told from the one of the picture before only by its time and textures: an HDR10 picture has no time
# (dvbridge_render_plain()) and its view is copied into the same textures, so the next picture shows the last one.
PAIRS = [
    ('    k->picture = r->picture;\n',
     '    /* (mutant: the picture not named in the key) */\n'),
]
