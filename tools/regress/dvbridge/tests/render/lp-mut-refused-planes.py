# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for refused_pass_test.c: what the planes still had to dispatch never given back, as before
FILE = 'src/renderer.c'
PAIRS = [('        pl_dispatch_abort(pass->rr->dp, &planes[i].img.sh);\n    return false;', '        (void) planes;\n    return false;')]
