# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage headroom) of tools/dvbridge/dvbridge_render.c: a picture that libplacebo scales is not found to be:
# its scaling goes on with nothing beside it. headroom_test.c must fail it (grey, scaled after the upscaler).
PAIRS = [
    ('        h->scaled = fabsf(w - h->view.dst_width) > 1e-3f || fabsf(high - h->view.dst_height) > 1e-3f;\n',
     '        h->scaled = h->beside;\n'),
]
