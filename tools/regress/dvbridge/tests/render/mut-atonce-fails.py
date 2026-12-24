# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A variant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): a GPU that fails to make larger a picture that
# was mapped first, which is then drawn in the usual order.
PAIRS = [
    ('    return pl_render_image(r->renderer, &middle, target, &second);\n',
     '    return target && second.num_hooks < 0;\n'),
]
