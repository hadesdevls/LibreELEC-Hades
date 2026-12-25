# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage headroom) of tools/dvbridge/dvbridge_render.c: what the upscaler's shaders add beside an edge is not
# held to the luma of the film: a halo brighter than white, and one darker than black. headroom_test.c must fail it (edges).
PAIRS = [
    ('    h->luma = p->tex;\n    h->luma_rect',
     '    h->luma = NULL;\n    h->luma_rect'),
]
