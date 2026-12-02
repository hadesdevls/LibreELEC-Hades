# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for stereo3d_repeat_test.c (rg_edit): the mapping to the display left
# out of the key of a picture that a texture holds. A picture shown again after the mapping changed is taken as it was
# drawn with the mapping before: stereo3d_repeat_test.c must see the windows apart in the sequences.
PAIRS = [
    ('    k->key.hdr10_mapping = r->hdr10_mapping;\n',
     '    /* (mutant: the mapping left out) */\n'),
]
