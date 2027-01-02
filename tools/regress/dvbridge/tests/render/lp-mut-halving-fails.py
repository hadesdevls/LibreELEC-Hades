# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of libplacebo (rg_libplacebo edit file) for halving_test.c: a GPU whose compiler refuses the shader that halves
# a picture as it reads it. Only that is to be given up: the picture is drawn at its own size, its luma as it is read.
FILE = 'src/renderer.c'
PAIRS = [
    ('    GLSL("color.rgb = sum; \\n"\n         "}                \\n");\n\n    pl_dispatch_abort(rr->dp, &img->sh);',
     '    GLSL("color.rgb = not GLSL; \\n"\n         "}                \\n");\n\n    pl_dispatch_abort(rr->dp, &img->sh);'),
]
