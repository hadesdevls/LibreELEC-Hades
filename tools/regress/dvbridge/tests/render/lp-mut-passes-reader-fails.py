# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of libplacebo (rg_libplacebo edit file) for passes_test.c: a GPU whose compiler refuses the shader that
# makes the composed luma as it reads it (src/renderer.c of the patched source). The same frame must be drawn again
# with the luma in a pass of its own: the same bytes, more passes.
FILE = 'src/renderer.c'
PAIRS = [
    ('    ccm_luma_sample(sh, &r->x, &binds, r->elv);\n    GLSL("} \\n");\n',
     '    ccm_luma_sample(sh, &r->x, &binds, r->elv);\n    GLSL("not GLSL; } \\n");\n'),
]
