# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for refused_pass_test.c: the shader of the error diffusion not given
# back where the pass before it is refused (src/renderer.c of the patched source).
FILE = 'src/renderer.c'
PAIRS = [
    ('    // (not run where the pass before it failed)\n    pl_dispatch_abort(rr->dp, &dsh);\n',
     ''),
]
