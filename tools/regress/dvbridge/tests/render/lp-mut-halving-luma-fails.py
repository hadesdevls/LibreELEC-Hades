# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of libplacebo (rg_libplacebo edit file) for halving_test.c: a GPU whose compiler refuses the luma composed by
# the shader that reads it, in both of those that do. Only that is to be given up: the picture is still halved as it is
# read, from a luma drawn apart.
FILE = 'src/renderer.c'
PAIRS = [
    ('    ccm_luma_sample(sh, &r->x, &binds, r->elv);\n    GLSL("} \\n");\n',
     '    ccm_luma_sample(sh, &r->x, &binds, r->elv);\n    GLSL("not GLSL; } \\n");\n'),
    ('            ccm_luma_sample(sh, &pass->ccm_read->x, &binds, pass->ccm_read->elv);\n',
     '            ccm_luma_sample(sh, &pass->ccm_read->x, &binds, pass->ccm_read->elv);\n            GLSL("not GLSL; \\n");\n'),
]
