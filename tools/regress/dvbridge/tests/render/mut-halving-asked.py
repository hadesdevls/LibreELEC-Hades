# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of the bridge (dvbridge_render.c) for halving_test.c, with a GPU that refuses the shader that halves a picture
# as it reads it: asked for again at every picture, as if it had not failed.
PAIRS = [
    ('        ok = r->halve_failed = render_again(r, image, target, params);\n',
     '        ok = render_again(r, image, target, params);\n'),
]
