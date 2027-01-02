# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for refused_pass_test.c: the chroma of a picture that is halved as it
# is read, scaled up across the axis, not given back where its pass is refused (src/renderer.c of the patched source).
FILE = 'src/renderer.c'
PAIRS = [
    ('    const pl_tex out = img_tex(pass, &img);\n    pl_dispatch_abort(rr->dp, &img.sh);\n    return out;',
     '    const pl_tex out = img_tex(pass, &img);\n    return out;'),
]
