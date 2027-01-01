# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for refused_pass_test.c: an image left with a texture and a shader, as before
FILE = 'src/renderer.c'
PAIRS = [('    if (!img->tex)\n        img->sh = pl_dispatch_begin(pass->rr->dp);\n    img->err_msg', '    img->sh = pl_dispatch_begin(pass->rr->dp);\n    img->err_msg')]
