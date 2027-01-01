# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for refused_pass_test.c: the picture between the two passes of a scaler never given back, as before
FILE = 'src/renderer.c'
PAIRS = [('        pl_dispatch_abort(rr->dp, &img.sh);\n        src2.scale', '        src2.scale')]
