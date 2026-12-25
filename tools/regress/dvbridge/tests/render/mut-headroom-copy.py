# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage headroom) of tools/dvbridge/dvbridge_gl_pack.c: the copy into the framebuffer holds the picture within
# [0, 1]. headroom_test.c must fail it (grey).
PAIRS = [
    ('        const bool beyond = c->headroom && form.range;\n',
     '        const bool beyond = false;\n'),
]
